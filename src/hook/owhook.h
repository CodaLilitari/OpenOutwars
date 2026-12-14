/* OpenOutwars hook DLL: shared declarations.
 *
 * Phase 2 replaces original functions one at a time inside the running
 * 32-bit game. Replacement cores are plain 64-bit-clean C with fixed-width
 * types and no OS calls; the thin OS-facing layer (proxy, patching, Win32
 * adapters) is the only Windows-specific part, so the same cores build the
 * standalone later. Provenance for every replacement is recorded in
 * docs/replacements.md. */
#ifndef OWHOOK_H
#define OWHOOK_H

#include <stdint.h>
#include <stddef.h>

typedef struct ow_cb_args ow_cb_args;

/* cd_find.c: the original cd_find_drive_by_label (GOG 0x4CE89C, intact at
 * trial:0x4CDBAC), with the two OS queries injected so the logic can be
 * parity-tested off Windows.
 *
 * drive_type(letter) returns the GetDriveTypeA value for "<letter>:\\"
 * (5 == DRIVE_CDROM). volume_label(letter, buf, buf_len) fills buf with the
 * volume label of "<letter>:" and returns nonzero on success, mirroring
 * GetVolumeInformationA. equal_nocase(a, b) mirrors
 * CompareStringA(LOCALE_SYSTEM_DEFAULT, NORM_IGNORECASE) == CSTR_EQUAL.
 * Returns the drive letter ('A'..'Z') or -1, and stores the same value
 * through cache (the game's g_cdDriveLetter, 0xFA3478) when cache != NULL. */
typedef uint32_t (*ow_drive_type_fn)(int32_t letter);
typedef int32_t (*ow_volume_label_fn)(int32_t letter, char *buf, uint32_t buf_len);
typedef int32_t (*ow_label_equal_fn)(const char *a, const char *b);

int32_t ow_cd_find_drive_by_label(const char *wanted,
                                  ow_drive_type_fn drive_type,
                                  ow_volume_label_fn volume_label,
                                  ow_label_equal_fn label_equal,
                                  int32_t *cache);

/* cd_find.c: the disc helpers over the find entry
 * (live, the adapter's find calls the game entry
 * 0x4CE89C so the OW_CD_FINDER mode applies).
 * cd_detect_discs (0x4CEC78): bit0/bit1 when the
 * find for label1/label2 returns >= 'A'.
 * cd_get_drive (0x4CECA8): disc 0 tries label1 then
 * label2; other discs sprintf the label through
 * label_fmt ("OUTWARS_CD%i", formatted bounded
 * here) and find that.
 * cd_require_disc (0x4CECEC): search, prompt with
 * ui_message_box_res ids (plain 0x19 disc 0 /
 * 0x16+disc for the first two misses, then the
 * cancel-capable 0x1A/0x1B resp. 0x17/0x18 by the
 * EDX flag; answer 2 cancels), re-search until
 * found or cancelled; flag set + still missing
 * runs the fatal exit at 0x4D9980. Returns the
 * letter or -1. The game's disc==1 direct-label
 * branches are dead (the second jne reuses the
 * disc==0 test's flags), so disc 1 formats like
 * any other nonzero disc - transcribed. */
typedef int32_t (*ow_cd_find_fn)(const char *wanted);

int32_t ow_cd_detect_discs(const char *label1,
                           const char *label2,
                           ow_cd_find_fn find);
int32_t ow_cd_get_drive(int32_t disc, const char *label1,
                        const char *label2,
                        const char *label_fmt,
                        ow_cd_find_fn find);

typedef struct {
    int32_t (*message_res)(int32_t id, int32_t arg);
    void (*exit_fn)(void); /* 0x4D9980 */
} ow_cd_require_ops;

int32_t ow_cd_require_disc(int32_t disc, int32_t flag,
                           const char *label_fmt,
                           ow_cd_find_fn find,
                           const ow_cd_require_ops *ops);

/* cd_find.c: drive_is_cdrom (0x4CE804: the sete/and
 * pair on GetDriveTypeA("%c:\\") == 5, returning
 * 0/1) and cd_next_cdrom_drive (0x4CE83C: start
 * clamped up to 'A', walk to 'Z' testing each with
 * the same inlined test, letter or -1; a start past
 * 'Z' returns -1 without testing). */
int32_t ow_drive_is_cdrom(int32_t letter,
                          ow_drive_type_fn drive_type);
int32_t ow_cd_next_cdrom_drive(int32_t first,
                               ow_drive_type_fn drive_type);

/* angles.c: sin_cos (0x4C5440) and angles_to_matrix (0x4C5DB0).
 * table is the game's quarter-wave sine table (1024 i32 entries of 4.12
 * fixed point, sintab.dat in memory at 0x1329B18). angles are i16 x, y, z
 * in 4096ths of a turn; out is the 3x3 i32 (4.12) matrix by rows
 * Ry(y) Rx(x) Rz(z). Returns out, like the original. */
void ow_sin_cos(const int32_t *table, int32_t angle,
                int32_t *sin_out, int32_t *cos_out);
int32_t *ow_angles_to_matrix(const int32_t *table, const int16_t angles[3],
                             int32_t out[9]);

/* angles.c: approach_i32 (0x4C650C, EAX cur, EDX target,
 * EBX rate) and approach_diff_i32 (0x4C6570, EAX diff,
 * EDX cur, EBX target, ECX rate). step is
 * (20 * diff * rate / scale) / 100, truncating; scale is
 * the [0x52CEC4] value the game reads through the getter
 * at 0x4CC544 on every call. A zero step short of the
 * target nudges by one toward it (diff <= 0 nudges down,
 * matching the diff variant's signed test), and the
 * result never overshoots the target. */
int32_t ow_approach_i32(int32_t cur, int32_t target, int32_t rate,
                        int32_t scale);
int32_t ow_approach_diff_i32(int32_t diff, int32_t cur,
                             int32_t target, int32_t rate,
                             int32_t scale);

/* mat3.c: the fixed-point helpers at 0x4C6610..0x4C68B8. Matrices are
 * 9 x i32 by rows (4.12); every component sums its three products in
 * 32-bit wrap and shifts once >> 12 (arithmetic). */
void ow_mat3_mul_vec(const int32_t m[9], const int32_t v[3], int32_t out[3]);
/* 0x4DE950. Two transposed bases supply six signed plane tests. */
int32_t ow_hierarchy_visible(const int32_t *center, int32_t radius,
                             const int32_t *offset, const int32_t *first,
                             const int32_t *second, int32_t shift,
                             int32_t bypass, int32_t range);

void ow_mat3_mul_vec_t(const int32_t m[9], const int32_t v[3], int32_t out[3]);
void ow_mat3_mul_vec_i16(const int32_t m[9], const int16_t v[3], int32_t out[3]);
void ow_vec3_normalize(const int32_t v[3], int32_t out[3]);
int32_t ow_vec3_distance(const int32_t a[3], const int32_t b[3]);

/* vec.c: atan2 over the i16 table at 0x52D7A4 (513 entries), the
 * global-matrix premultiply, the float vertex transforms and projection
 * over the view globals (float matrix, offset, then centre/scale at
 * view[16..19]), and the two-pass angle wraps (2047 stays 2047). */
int32_t ow_atan2_fixed(const int16_t *table, int32_t y, int32_t x);
void ow_mat3_mul_global(const int32_t g[9], const int32_t m[9], int32_t out[9]);
/* 0x4C6110 uses i32 input. Both offset transforms multiply by
 * the same matrix rows after adding view[9..11] (0x4C6084, 0x4C5FF8). */
void ow_vec3_xform_f(const float *view, const int32_t in[3], float out[3]);
void ow_vec3_xform_f_off(const float *view, const int32_t in[3], float out[3]);
void ow_vec3_xform_f16(const float *view, const int16_t in[3],
                       float out[3]);
void ow_vec3_project(const float *proj, float v[13]);
void ow_angles_wrap_i32(int32_t a[3]);
void ow_angles_wrap_i16(int16_t a[3]);
int32_t ow_angle_wrap_i32(int32_t *a);
void ow_angle_wrap_i16(int16_t *a);

/* motion.c: angles_blend_toward (0x414FE0), motion_channel_sample
 * (0x415134) and motion_root_sample (0x415578). Records are taken by
 * pointer in their in-memory layouts (see motion.c); slot is the actor
 * channel slot (angles at +0x04, frame at +0x0C). Interpolation truncates
 * (the game's float_round is frndint with chop). */
void ow_angles_blend_toward(const int16_t cur[3], const int16_t target[3],
                            int16_t out[3], float factor);
/* motion.c: shared by-value register caller type for the
 * motion cores (the motion_load_system core that first
 * used it was superseded by ow_motion_read_bvh, batch
 * 134: same function at its true entry 0x415E54). */
typedef struct {
    int32_t (*call_regs)(uint32_t va, ow_cb_args *args);
} ow_motion_ops;

/* motion.c: motion_read_named (0x415CD8) and the skeleton
 * binders (0x414C20 by word at record+2, getter 0x414D1E,
 * 0x414D68 by explicit type). Named read takes the archive
 * in EAX, the name in EDX and the output record in EBX:
 * ff_open_entry(archive, name) (NULL slot gives up), reads
 * the count dword, bounds-checks 19*count + cursor
 * (0x64325C) against 0x21340 (failing without closing),
 * reads count*152 bytes at 0x53985C + cursor*8, closes the
 * slot, stamps out+0x170 = 0x13 and out+0x174 = pool,
 * advances the cursor by 19*count, trunc-biases each
 * frame's word at +2 by the 0x520690 double (-578.56) through
 * float_round (frndint chop), stamps the 18 channel records
 * (stride 0x14: +0 count, +4 pool+8*(i+1), +8 0x13, +0xC 2,
 * +0x10 byte 2) at the output and the tail fields
 * (+0x168 frames, +0x16C/+0x178 2, +0x17C 1,
 * +0x180 2*frames-1); returns 1 on success.
 * The skeleton tables for the eight marine types start at
 * 0x5395FC stride 0x4C; binders call 0x415540 / 0x4157A4. */
typedef struct {
    uint8_t *pool_cursor; /* 0x64325C */
    uint8_t *named_base;  /* 0x53985C */
} ow_motion_read_globals;

int32_t ow_motion_read_named(const void *archive, const char *name,
                             uint8_t *out,
                             const ow_motion_read_globals *g,
                             const ow_motion_ops *ops);
const uint8_t *ow_skeleton_table_for(int32_t type,
                                     const uint8_t *tables);
void ow_skeleton_bind(uint8_t *record, const uint8_t *tables,
                      const ow_motion_ops *ops);
void ow_skeleton_bind_b(uint8_t *record, int32_t type,
                        const uint8_t *tables,
                        const ow_motion_ops *ops);

/* motion.c: skeleton_add_node (0x415540), skeleton_clear
 * (0x41555C, newly mapped) and actor_set_skeleton (0x4157A4).
 * add_node stores the node at table[word(node+0x34)-1] when
 * its opcode byte is 5 and sets table+0x48; clear zeroes the
 * 0x48 table bytes and the flag. set_skeleton stores each of
 * the 18 table entry addresses in an actor's 0x10-stride slots,
 * clearing each +0xC. apply reads the current node through it. */
void ow_skeleton_add_node(uint8_t *table, uint8_t *node);
void ow_skeleton_clear(uint8_t *table);
void ow_actor_set_skeleton(uint8_t *actor, const uint8_t *table);

/* motion.c: motion playback - motion_load (0x414F30),
 * motion_set_start (0x414E88), motion_start (0x4157C8) and
 * motion_advance (0x41580C). The 30 motion slots at
 * 0x533B0C stride 0x308 hold a male record at +0 and a
 * female record at +0x184, loaded from "motion.ff" by the
 * name tables at 0x5278E0/0x527958; slots 3, 10, 12 and
 * 15..29 get their +0x17C loop bytes cleared. Actor fields:
 * +0x134 current record, +0x138 time, +0x13C speed divisor
 * (start sets 8 and time = -abs(delay), the delay byte per
 * slot at 0x5277D0), +0x120 root sample out, channel slots
 * stride 0x10 from +0. set_start also runs the 0x4CDC84
 * (0x66, 0) edge detector over the counter/flag pair at
 * 0x533B04/0x533B08 (wraps at 30) and starts nothing when
 * the low byte of its first index is 30. advance scales the
 * record period and each channel's ticks by 8/divisor into
 * the record temporarily, samples root then channels
 * (restoring each channel's +0xC to its unscaled byte, as
 * the original does), restores the period and adds dt. */
typedef struct {
    uint8_t *motion_slots;      /* 0x533B0C */
    const int8_t *delays;       /* 0x5277D0 */
    int32_t *cycle_counter;     /* 0x533B04 */
    int32_t *cycle_flag;        /* 0x533B08 */
} ow_motion_play_globals;

void ow_motion_load(uint8_t *archive, const char *archive_name,
                    uint8_t *slots, const char *const *names_a,
                    const char *const *names_b,
                    const ow_motion_read_globals *rg,
                    const ow_motion_ops *ops);
void ow_motion_start(uint8_t *actor, uint8_t *record, int32_t delay);
void ow_motion_set_start(uint8_t *actor, int32_t first, int32_t second,
                         const ow_motion_play_globals *g,
                         const ow_motion_ops *ops);
void ow_motion_advance(uint8_t *actor, int32_t dt);

/* motion.c: motion_apply (0x4159AC), motion_ended
 * (0x415ACC), motion_ended_or_looping (0x415B0C),
 * motion_pool_reset (0x415B68) and motion_read_file
 * (0x415B74, the loose-file twin of motion_read_named
 * through file_open 0x4CE158/read 0x4CE4D8/close
 * 0x4CE640, failing unclosed on the same bounds check).
 * apply adds the aim words at actor+0x128/0x12A/0x12C
 * into channel slot 1's angles and actor+0x130 into
 * slot 0's first angle, decays the three aim words
 * toward 0 through 0x4C650C (rate 0x12), writes each
 * live channel's matrix (angles_to_matrix at node
 * child+4) and the root words at +0x120.. as dwords at
 * child+0x28..., then takes the +0x130 word back out
 * of slot 0. The ended pair compares time against
 * (period<<3)/divisor over the FULL period dword; the
 * looping variant also reports done while a looping
 * motion is still running. pool_reset zeroes the
 * 0x64325C cursor dword. */
int32_t ow_motion_apply(uint8_t *actor, const int32_t *sintab,
                        const ow_motion_ops *ops);
int32_t ow_motion_ended(const uint8_t *actor);
int32_t ow_motion_ended_or_looping(const uint8_t *actor);
void ow_motion_pool_reset(const ow_motion_read_globals *g);
int32_t ow_motion_read_file(const char *name, uint8_t *out,
                            const ow_motion_read_globals *g,
                            const ow_motion_ops *ops);

void ow_motion_sample_channel(int32_t *slot, const void *record,
                              int32_t time, int32_t loop);
void ow_motion_sample_root(const void *motion, int16_t out[3],
                           int32_t time, int32_t period);

/* ff.c: the .ff archive layer's pure parts - ff_init (0x4CD2DC),
 * ff_open_entry (0x4CD5E8), ff_read (0x4CD760), ff_seek (0x4CD7C0),
 * ff_close (0x4CD534) - plus the comparator and binary search they build
 * on (ff_compare_names 0x4CD2D0 -> the stricmp at 0x5000FB, and the
 * bsearch clone at 0x5057E5). Structures mirror the game's layouts; on the
 * 32-bit hook build the offsets are the game's, which the tests assert.
 * ff_close's OS calls are injected (ow_ff_close_ops). */
typedef struct {
    uint32_t offset;
    char name[40];
} ow_ff_entry; /* 44 bytes */

typedef struct {
    int32_t in_use;              /* +0x00: 1 = open handle */
    uint32_t cursor;             /* +0x04: absolute offset into the view */
    uint32_t size;               /* +0x08: entry size in bytes */
    const ow_ff_entry *entry;    /* +0x0C */
} ow_ff_slot; /* 16 bytes */

typedef struct {
    uint8_t path[0x12C];         /* +0x000: archive path area (untouched here) */
    uint32_t pin_count;          /* +0x12C: view pins; ff_close no-ops while nonzero */
    uintptr_t file_handle;       /* +0x130 */
    uintptr_t mapping_handle;    /* +0x134 */
    const ow_ff_entry *table;    /* +0x138 */
    const uint8_t *view;         /* +0x13C: mapped file base */
    uint32_t count;              /* +0x140: table entries incl. sentinel */
    ow_ff_slot *slots;           /* +0x144 */
    uint32_t max_slots;          /* +0x148 */
    uint32_t data_size;          /* +0x14C: sentinel offset ff_open caches here */
} ow_ff_archive;

typedef int32_t (*ow_ff_cmp_fn)(const void *key, const void *elem);

int32_t ow_ff_stricmp(const char *a, const char *b);
int32_t ow_ff_compare_names(const void *key, const void *elem);
const void *ow_ff_bsearch(const void *key, const void *base, uint32_t num,
                          uint32_t size, ow_ff_cmp_fn cmp);
void ow_ff_init(ow_ff_archive *arc);
ow_ff_slot *ow_ff_open_entry(ow_ff_archive *arc, const char *name);
uint32_t ow_ff_read(const ow_ff_archive *arc, ow_ff_slot *handle,
                    void *dst, int32_t size);
int32_t ow_ff_seek(ow_ff_slot *handle, int32_t offset, int32_t whence);

/* ff.c neighbours: ff_close_entry (0x4CD6CC), the direct-pointer pair
 * ff_get_ptr / ff_release_ptr (0x4CD6E8 / 0x4CD720, which pin and unpin
 * the mapped view through pin_count), and ff_tell (0x4CD852). The last
 * three have no callers in the GOG exe - the game only uses the copying
 * API - but they are part of the layer's contract, so the cores exist
 * and are parity-tested offline and hooked like the rest. */
int32_t ow_ff_close_entry(ow_ff_slot *handle);
const uint8_t *ow_ff_get_ptr(ow_ff_archive *arc, ow_ff_slot *handle,
                             int32_t offset, int32_t size);
int32_t ow_ff_release_ptr(ow_ff_archive *arc, ow_ff_slot *handle,
                          int32_t offset, int32_t size);
int32_t ow_ff_tell(const ow_ff_slot *handle);

typedef struct {
    void (*unmap_view)(const void *view);
    void (*close_handle)(uintptr_t handle);
    void (*free_mem)(void *p);
} ow_ff_close_ops;
void ow_ff_close(ow_ff_archive *arc, const ow_ff_close_ops *ops);
/* ff.c: ff_close_wrap (0x4CD338) - ff_close returning
 * the archive pointer unchanged (EBX preserved). */
ow_ff_archive *ow_ff_close_wrap(ow_ff_archive *arc,
                                const ow_ff_close_ops *ops);

/* ff.c: path_join (0x4CEC10) - writes dir + "\" + name into dst when the
 * total length is below dst_size and returns 0; returns 1 and leaves
 * dst untouched when it would not fit. General helper (7 call sites);
 * ff_open uses it for its search paths and ignores the return value. */
int32_t ow_path_join(char *dst, uint32_t dst_size,
                     const char *dir, const char *name);

/* ff.c: ff_open (0x4CD344) with its OS calls injected. resource_view
 * reports an RCDATA resource of the path's name: *found 1 with the
 * locked view (NULL view = failure, no file fallback), or *found 0 to
 * try the file system. create_file returns (uintptr_t)-1 on failure,
 * create_mapping 0, map_view NULL, alloc_slots zeroed memory or NULL.
 * search mirrors the game globals at 0xFA2B6C (count, then that many
 * directory strings) and is re-read through the pointer each attempt,
 * like the original. */
typedef struct {
    const uint8_t *(*resource_view)(const char *path, int32_t *found);
    uintptr_t (*create_file)(const char *path);
    uintptr_t (*create_mapping)(uintptr_t file);
    const uint8_t *(*map_view)(uintptr_t mapping);
    ow_ff_slot *(*alloc_slots)(uint32_t bytes);
    void (*close_archive)(ow_ff_archive *arc);
} ow_ff_open_ops;

typedef struct {
    int32_t count;
    const char *dirs[1];
} ow_ff_search_dirs;

int32_t ow_ff_open(ow_ff_archive *arc, const char *path, uint32_t max_slots,
                   const ow_ff_open_ops *ops,
                   const ow_ff_search_dirs *search);

/* ff.c: the shell archive wrappers over the game globals g_ffCurrent
 * (0xFA347C), the flag at 0xFA3480 and g_shellArchive (0xFA3484):
 * ff_set_current (0x4CE044), ff_open_shell_archive (0x4CE058 - makes
 * the shell archive current whether the open worked or not) and
 * ff_close_shell_archive (0x4CE080 - clears current, still sets the
 * flag). The globals are passed in so the cores stay OS-free. */
void ow_ff_set_current(ow_ff_archive **current, uint32_t *current_flag,
                       ow_ff_archive *arc);
int32_t ow_ff_open_shell_archive(ow_ff_archive *shell,
                                 ow_ff_archive **current,
                                 uint32_t *current_flag,
                                 const char *path, uint32_t max_slots,
                                 const ow_ff_open_ops *ops,
                                 const ow_ff_search_dirs *search);
void ow_ff_close_shell_archive(ow_ff_archive *shell,
                               ow_ff_archive **current,
                               uint32_t *current_flag,
                               const ow_ff_close_ops *ops);

/* spt.c: spt_keyword_id (0x4936A0). table is the game's keyword table
 * (87 entries of 81 bytes: id byte, then the NUL-terminated name).
 * Returns the id byte, or 0xFF when the token is not a keyword. */
int32_t ow_spt_keyword_id(const uint8_t *table, const char *token);


/* spt.c: control_ctor (0x490B34) and label_ctor
 * (0x491618) - pure field initializers over the SPT
 * control record (EAX record in/out). control sets the
 * -1/0xFFFF/0x1414 heads, the zero field groups, +0xC4
 * = 1, +0xA8 = -1, the caller-supplied class pointer at
 * +0xD8 (game 0x526FB0), then copies +0x90 -> +0x8C,
 * +0xA0 -> +0x94/+0x98/+0x9C and +0xC -> +8/+0x10/+0x14.
 * label runs control first, zeroes +0x10F4..+0x1118,
 * installs its own class pointer (game 0x526F7C),
 * clears byte +0xDC and stamps the colour constants
 * 0xFFFFFF/0xCE/0xFFFF/0x3F3F3F/0xFF00 at
 * +0x10DC..+0x10EC, +0x10F0 = 0, +0x1114 = +0x1118. */
uint8_t *ow_control_ctor(uint8_t *record, uint32_t vtable);
uint8_t *ow_label_ctor(uint8_t *record, uint32_t control_vtable,
                       uint32_t label_vtable);

/* spt.c: the derived SPT constructors - scrollbar_ctor
 * (0x487AF0), hscrollbar_ctor (0x48B21C), vscrollbar_ctor
 * (0x48B27C), animation_ctor (0x492958) and textbox_ctor
 * (0x4A3064). All run control_ctor first, zero their
 * 8-dword sub-records via the 0x490A58 pattern, stamp
 * their class pointer at +0xD8 (game 0x526E14 / 0x526DE0
 * / 0x526DAC / 0x526F48 / 0x527184) and field constants.
 * scrollbar also calls the helpers at 0x48AF7C and
 * 0x48B0F8 mid-construction (by VA through ops), packs
 * its colours (0x808080 / 0xFFFFFF / 0xFF0000 /
 * 0x3F0000 / 0x8000 - the register dance in the original
 * computes exactly these) and leaves +0xFC zeroed again
 * after an earlier 5. h/v variants only restamp the
 * class pointer and +0x24C (0 / 1). animation zeroes
 * the +0x2F0..+0x3EC dword run. textbox ends by calling
 * the function pointer stored at 0x14106DC with
 * (record+0xFC, 0x52396C) as two stack args through
 * ops->call_indirect, then zeroes +0x374. */
/* spt.c: spt_zero8 (0x490A58) - zeroes eight
 * dwords at EAX; the derived ctors share it. */
void ow_spt_zero8(uint8_t *p);

typedef struct {
    int32_t (*call_regs)(uint32_t va, ow_cb_args *args);
    int32_t (*call_indirect)(ow_cb_args *args);
} ow_spt_ctor_ops;

uint8_t *ow_scrollbar_ctor(uint8_t *record, uint32_t control_vtable,
                           uint32_t scrollbar_vtable,
                           const ow_spt_ctor_ops *ops);
uint8_t *ow_hscrollbar_ctor(uint8_t *record,
                            uint32_t control_vtable,
                            uint32_t scrollbar_vtable,
                            uint32_t hscrollbar_vtable,
                            const ow_spt_ctor_ops *ops);
uint8_t *ow_vscrollbar_ctor(uint8_t *record,
                            uint32_t control_vtable,
                            uint32_t scrollbar_vtable,
                            uint32_t vscrollbar_vtable,
                            const ow_spt_ctor_ops *ops);
uint8_t *ow_animation_ctor(uint8_t *record,
                           uint32_t control_vtable,
                           uint32_t animation_vtable);
uint8_t *ow_textbox_ctor(uint8_t *record, uint32_t control_vtable,
                         uint32_t textbox_vtable,
                         const void *fn_table,
                         const ow_spt_ctor_ops *ops);

/* spt.c: listbox_ctor (0x449528) and listview_ctor
 * (0x44C488) - the big-record constructors. Both run
 * control_ctor, zero the sub-record at +0x14278 /
 * +0xC4444, stamp their class pointer (game 0x525AD4 /
 * 0x525B1C) and field/colour groups, allocate a nested
 * scrollbar via operator_new (0x4D91AC, 0x280 bytes,
 * NULL skipped) constructed by ow_scrollbar_ctor and
 * stored at +0x142A8 / +0xC4464, then call the attach
 * helpers (0x48ADC8 / 0x48ADD0 with EDX = record, then
 * 0x48B1E4 with EDX = 0). listbox then runs 150 items
 * (stride 0x220 at record+0x220): per item it restamps
 * +0xB8 = 1, calls the 0x14106DC indirect with
 * (record+0x108 + i*0x220, fn_table 0x5211F0), writes
 * item fields +0xE8 = 0, +0xEC/+0xF0 = -1, +0x104 = i
 * and zeroes the dword array at +0x13FC8. listview
 * zeroes the paired +0x100/+0x128-based runs, then per
 * item calls 0x44BC40 (EAX record, EDX i, ECX
 * record+4+4i) and zeroes +0xC4194+4i. Both finish with
 * the +0xE0.. group zeroed again, +0xDC = -1,
 * +0xCC = 1. */
uint8_t *ow_listbox_reset(uint8_t *record, const void *fn_table,
                          const ow_spt_ctor_ops *ops);
uint32_t ow_listbox_layout(uint8_t *record);
int32_t ow_listbox_scroll_to(uint8_t *record, int32_t index);
int32_t ow_listbox_deselect(uint8_t *record);
int32_t ow_listbox_previous(uint8_t *record);
/* Low dword is index or -1, high dword is the final EDX. */
uint64_t ow_listbox_select(uint8_t *record, int32_t index);
uint8_t *ow_listbox_ctor(uint8_t *record, uint32_t control_vtable,
                         uint32_t scrollbar_vtable,
                         uint32_t listbox_vtable,
                         const void *fn_table,
                         const ow_spt_ctor_ops *ops);
uint8_t *ow_listview_ctor(uint8_t *record, uint32_t control_vtable,
                          uint32_t scrollbar_vtable,
                          uint32_t listview_vtable,
                          const void *item_fn_table,
                          const ow_spt_ctor_ops *ops);

/* spt.c: scrollbar field setters (0x48ADC8 -> +0x224,
 * 0x48ADD0 -> +0x228, 0x48B1E4 -> +0x15C; EAX record,
 * EDX value, one store each), the geometry layouts
 * (0x48AF7C / 0x48B0F8: mirror-symmetric field sums
 * around the +0x23C/+0x240 base and +0x170 step, keyed
 * on the orientation dword +0x24C == 1), and
 * listview_item_init (0x44BC40: sets owner +0xB8 = 1,
 * calls the 0x14106DC indirect ten times over the
 * 5352*index-strided item's +0x1A4 sub-array (stride
 * 0x200, table 0x5211F4) stamping -1 into
 * +0x15AC+4k, then +0x15A8/+0x15D4 = -1, +0x15A4 = 0,
 * +0x1688 = index; the ECX argument the listview
 * caller passes is never read). The ctor cores above
 * call these directly; on a failed scrollbar
 * allocation they skip the attach stores where the
 * original would dereference NULL (documented
 * divergence, ledger #56). */
void ow_scrollbar_set_224(uint8_t *scrollbar, int32_t value);
void ow_scrollbar_set_228(uint8_t *scrollbar, int32_t value);
void ow_scrollbar_set_15c(uint8_t *scrollbar, int32_t value);
void ow_scrollbar_layout_a(uint8_t *record);
void ow_scrollbar_layout_b(uint8_t *record);
void ow_listview_item_init(uint8_t *record, int32_t index,
                           const void *fn_table,
                           const ow_spt_ctor_ops *ops);

/* spt.c: scrollbar_set_27c (0x48ADC0, single store),
 * scrollbar_thumb (0x48AD4C: step = (span<<8)/range
 * with unsigned divisions over +0xEC..+0x154,
 * range = [F0]-[EC], span = [14C]-[148]),
 * scrollbar_finish (0x48AB40) and scrollbar_set_rect
 * (0x48AC50, ret 4: fifth arg h on the stack) sharing
 * one tail (heads copied to +0xDC..+0xE8, layouts,
 * the +0x148/+0x14C orientation pick, thumb, +0x22C
 * = 1); finish first seeds +0x23C.. from the record
 * heads +8..+0x14, set_rect from its args, and finish
 * also sets +0x268 = [244]+2 and calls 0x4F466C
 * (EAX = the field, EBX=ECX=EDX = 0xFF) for each
 * nonzero dword at +0x204..+0x210. textbox_finish
 * (0x4A45E8) derives the inset rect once (+0x31C
 * latch), always copies heads/sums to +0x2FC.., and
 * ends in the flag cascade over +0x344 whose
 * `or dl,bit` / test-edx guards can never be zero,
 * so the colour copies it guards never run -
 * transcribed literally (dead as compiled). */
void ow_scrollbar_set_27c(uint8_t *scrollbar, int32_t value);
void ow_scrollbar_thumb(uint8_t *record);
void ow_scrollbar_finish(uint8_t *record,
                         const ow_spt_ctor_ops *ops);
void ow_scrollbar_set_rect(uint8_t *record, int32_t x, int32_t y,
                           int32_t w, int32_t h,
                           const ow_spt_ctor_ops *ops);
void ow_textbox_finish(uint8_t *record);

/* spt.c: control_dirty (0x490C24) / control_sync
 * (0x490C7C) and the scrollbar pair (0x48A9F0 /
 * 0x48AA4C). dirty returns 1 when any live field
 * differs from its shadow: control compares byte
 * record+4 against +0xA8, +0xBC->+0xAC, +0xC4->+0xB0,
 * +0xC8->+0xB4 and +0xB8 against 0; sync copies live
 * into shadow and clears +0xB8. scrollbar_dirty adds
 * +0xFC<->+0x100, +0x250<->+0x25C, +0x254<->+0x260,
 * +0x258<->+0x264 on top of the control check;
 * scrollbar_sync likewise extends control_sync. */
int32_t ow_control_dirty(const uint8_t *record);
void ow_control_sync(uint8_t *record);
int32_t ow_scrollbar_dirty(const uint8_t *record);
void ow_scrollbar_sync(uint8_t *record);

/* spt.c: container_ctor (0x4202A0), container_finish
 * (0x4203C8) and container_add (0x420400). The ctor
 * runs control_ctor, zeroes the sub-record at +0x13C,
 * stamps class 0x5257E0, zeroes +0xDC (count), +0xE4
 * and the +0xE8..+0x10C run, then the colour/limit
 * group at +0x120..+0x138. finish derives the bounds
 * +0x110/+0x114 = heads +8/+0xC and +0x118/+0x11C =
 * heads + sizes +0x10/+0x14. add appends EDX at
 * +0xE8 + count*4, increments the count and returns
 * the new count. */
uint8_t *ow_container_ctor(uint8_t *record, uint32_t control_vtable,
                           uint32_t container_vtable);
void ow_container_finish(uint8_t *record);
int32_t ow_container_add(uint8_t *record, int32_t item);

/* spt.c: spt_read_token (0x493508). ctable is the Watcom ctype table
 * at 0x5273FC, indexed (byte + 1) & 0xFF as the original does (index 0
 * is EOF). getc_fn returns the next byte 0..255 or -1 at EOF (the
 * original stores only AL, so EOF and a 0xFF byte take the same path);
 * ungetc_fn pushes one byte back. Returns 1 with the token in buf
 * (possibly empty: a lone unconsumed-class character is eaten and
 * yields ""), or 0 at end of input. Like the original, an
 * unterminated comment or quote at EOF never returns. */
typedef struct {
    int32_t (*getc_fn)(void *stream);
    void (*ungetc_fn)(void *stream, int32_t ch);
} ow_spt_stream_ops;

int32_t ow_spt_read_token(const uint8_t *ctable,
                          const ow_spt_stream_ops *ops,
                          void *stream, char *buf);

/* spt.c: spt_parse_common_attrs (0x49398C) - EAX
 * control, DL keyword id, EBX stream; returns 1 when
 * the keyword was handled, else 0 with nothing read.
 * LOCATION (0x15) and DIMENSIONS (0x16) read two ints
 * to +8/+0xC and +0x10/+0x14. RIGHT/LEFT/ABOVE/BELOW
 * (0x41-0x44) and NEXT/PREV (0x45/0x46) read one int
 * to +0x94/+0x98/+0x9C/+0xA0/+0x8C/+0x90. INVISIBLE
 * (0x4A) clears +0xC4, DISABLED (0x4B) sets byte +4
 * and dword +0xC8, neither reading a token.
 * HOTSPOT (0x3F) and HOTSPOTRECT (0x40) store the
 * hit polygon at +0x38 with count +0x30 and +0x88=1.
 * FOCUS_AREA (0x26) and FOCUS_RECTANGLE (0x25) store
 * the focus polygon at +0x58 with count +0x34. The
 * rectangle forms read x,y,w,h and store four corners.
 * FOCUS_RECTANGLE sets +0xD0=1. HOTSPOTRECT also
 * supplies the focus polygon when +0xD0 is clear.
 * The other two forms read comma-separated pairs,
 * retaining at most four to keep both polygons separate.
 * FOCUS_AREA reads one final int to +0x94. Other ids
 * return 0. */
int32_t ow_spt_parse_common_attrs(uint8_t *control,
                                  int32_t keyword,
                                  const uint8_t *ctable,
                                  const ow_spt_stream_ops *ops,
                                  void *stream);


/* spt.c: spt_load_picture (0x490650) and
 * spt_parse_pictures (0x4936D8). load builds
 * "dir\name" in a 0x200 frame (bounded here; the game
 * sprintf is not), returns 0 for an empty name, and by
 * extension allocates the picture object through
 * operator_new (0x4D91AC; .pcx 0xB8 bytes class
 * 0x526778, .tim 0x54 class 0x527160), runs the ctor
 * at 0x4F3EA0, stamps the class pointer at +0x34,
 * stores the object to *out_slot and calls vtable[1]
 * with (obj, path, 0) through ops->call_vfunc. BL=0
 * selects file input at 0x4F3F33. Other extensions
 * return 1 without storing. On a failed
 * allocation the original dereferences NULL; here the
 * store happens and the vcall is skipped (documented
 * divergence). parse_pictures reads up to four
 * comma-separated pictures into the set at +0..+0xC
 * with loaded flags at +0x10..: a "#n" token takes
 * pic_table[n] (game table at 0xF850B8) with flag 0,
 * anything else loads by name with the per-slot dir
 * string at load_str_base + 2*slot (game 0x523702)
 * and flag 1; continuation peeks use the same
 * fgetc/ungetc comma gate as common_attrs. */
typedef struct {
    int32_t (*call_regs)(uint32_t va, ow_cb_args *args);
    int32_t (*call_vfunc)(void *obj, const char *path, int32_t from_memory);
} ow_spt_pic_ops;

int32_t ow_spt_load_picture(const char *dir, const char *name,
                            uint32_t *out_slot, uint32_t pcx_vtable,
                            uint32_t tim_vtable,
                            const ow_spt_pic_ops *ops);

/* spt.c: spt_parse_button_attrs (0x49455C) and
 * spt_parse_toggle_attrs (0x494738). SELECTED (0x1F)
 * is a no-read handled marker for button; for toggle
 * it runs parse_pictures into control+0x1138.
 * FOCUS_PICTURE (0x20) reads one picture ("#n" table
 * reference or a load through load_str / focus_dir,
 * game strings at 0x52370A / 0x52370C) into
 * +0x111C / +0x1128 with the loaded flag at
 * +0x1120 / +0x112C, then two ints to the following
 * dwords. Toggle's GROUP (0x18) reads one int to
 * +0x111C. All other ids return 0 unread. */
int32_t ow_spt_parse_button_attrs(uint8_t *control,
                                  int32_t keyword,
                                  const uint32_t *pic_table,
                                  const char *load_str,
                                  const uint8_t *ctable,
                                  const ow_spt_stream_ops *ops,
                                  void *stream,
                                  const ow_spt_pic_ops *pic_ops,
                                  uint32_t pcx_vtable,
                                  uint32_t tim_vtable);
int32_t ow_spt_parse_toggle_attrs(uint8_t *control,
                                  int32_t keyword,
                                  const uint32_t *pic_table,
                                  const char *load_str_base,
                                  const char *focus_dir,
                                  const uint8_t *ctable,
                                  const ow_spt_stream_ops *ops,
                                  void *stream,
                                  const ow_spt_pic_ops *pic_ops,
                                  uint32_t pcx_vtable,
                                  uint32_t tim_vtable);

/* spt.c: spt_parse_slider_attrs (0x494948). PICTURE
 * (0x1E) and SLIDE (0x21) delegate to parse_pictures
 * at +0xFC / +0x11C. ORIENTATION (0x2A) reads a token,
 * runs the per-char helper at 0x501187 over it
 * (results discarded by the original, so the compare
 * stays case-sensitive - transcribed), then matches
 * "horizontal" -> +0xF8 = 1, "vertical" -> +0xF8 = 0,
 * else unhandled. MIN_MAX (0x38) stores the pair at
 * +0xEC/+0xF0 and clamps the live value at +0xF4 into
 * them. SLIDER_MIN (0x3A) / SLIDER_MAX (0x3B) store
 * pairs at +0xDC/+0xE0 and +0xE4/+0xE8. */
/* spt.c: the per-control body loop behind the button
 * body parser at 0x494610 and the toggle one at
 * 0x494820 (identical apart from the attrs callee;
 * new symbols assigned here). Entry registers are
 * EDX control, EBX caller name buffer, ECX stream.
 * The first token's atoi lands at control+0; then
 * keyword tokens (inline table scan in the game,
 * ow_spt_keyword_id here) dispatch own attrs, TEXT
 * (0x1C: next token to label_set_text 0x491818 by
 * VA) and PICTURE (0x1E: parse_pictures at
 * control+0x10F4), then common attrs. ENDOBJECT
 * (0x56) and EOF both return 1; an unhandled keyword
 * returns the failed common-attrs 0. */
int32_t ow_spt_parse_button_body(uint8_t *control, char *namebuf,
                                 const uint32_t *pic_table,
                                 const char *load_str_base,
                                 const char *button_dir,
                                 const uint8_t *ctable,
                                 const uint8_t *ktable,
                                 const ow_spt_stream_ops *ops,
                                 void *stream,
                                 const ow_spt_pic_ops *pic_ops,
                                 uint32_t pcx_vtable,
                                 uint32_t tim_vtable);
int32_t ow_spt_parse_toggle_body(uint8_t *control, char *namebuf,
                                 const uint32_t *pic_table,
                                 const char *load_str_base,
                                 const char *focus_dir,
                                 const uint8_t *ctable,
                                 const uint8_t *ktable,
                                 const ow_spt_stream_ops *ops,
                                 void *stream,
                                 const ow_spt_pic_ops *pic_ops,
                                 uint32_t pcx_vtable,
                                 uint32_t tim_vtable);

/* spt.c: spt_parse_textbox_attrs (0x494BDC) and its
 * body parser (0x49534C). Attrs: BG_PICTURE (0x19)
 * reads four ints into helper 0x4A4710 (record, v0,
 * v1, v2, stack v3); TEXTURE_FILE (0x1A) one int to
 * 0x4A473C; PICTURE (0x1E) delegates to
 * parse_pictures at +0x354; FOCUS_PICTURE (0x20) is
 * the one-picture form at +0x374/+0x378 (dir string
 * 0x523722) plus ints to +0x37C/+0x380; the colour
 * triples 0x2B..0x35 forward three ints each to
 * 0x4A4828/4850/4878/48A0/4760/4788/47B0/47D8/4800;
 * 0x37 calls 0x4A4750(record, 1) reading nothing.
 * The body loop differs from button/toggle: no
 * TEXT/PICTURE arms, and ENDOBJECT first runs
 * textbox_finish before returning 1. */
/* spt.c: the textbox field helpers the attrs
 * parser forwards to. textbox_quad (0x4A4710,
 * ret 4): +0x31C = 1 and the four ints (EDX/EBX/
 * ECX/stack) at +0x30C..+0x318. textbox_set_473c:
 * stores EDX at +0x348 only for values 1 and 2.
 * textbox_set_4750/4758: single stores at
 * +0x34C/+0x350. The nine colour helpers pack
 * (v0&FF)|((v1&FF)<<8)|((u8 v2)<<16) into their
 * field and OR their flag bit (fields +0x320..
 * +0x340, flags at +0x344/+0x345) - one core each,
 * named for the keyword that reaches them.
 * textbox_set_text_48c8 (0x4A48C8): assign the text
 * into the +0xFC string object through the
 * [0x14106DC] indirect, zero +0xE4, then store the
 * [0x14106E4] measure result at +0xE8.
 * textbox_get_text_48f8 (0x4A48F8): copy the +0xFC
 * string out through the same indirect (reversed
 * argument order). */
void ow_textbox_quad(uint8_t *record, int32_t v0, int32_t v1,
                     int32_t v2, int32_t v3);
void ow_textbox_set_473c(uint8_t *record, int32_t value);
void ow_textbox_set_4750(uint8_t *record, int32_t value);
void ow_textbox_set_4758(uint8_t *record, int32_t value);
void ow_textbox_colour_bg_normal(uint8_t *record, int32_t v0,
                                 int32_t v1, int32_t v2);
void ow_textbox_colour_bg_hilight(uint8_t *record, int32_t v0,
                                  int32_t v1, int32_t v2);
void ow_textbox_colour_bg_focus(uint8_t *record, int32_t v0,
                                int32_t v1, int32_t v2);
void ow_textbox_colour_bg_disabled(uint8_t *record, int32_t v0,
                                   int32_t v1, int32_t v2);
void ow_textbox_colour_text(uint8_t *record, int32_t v0,
                            int32_t v1, int32_t v2);
void ow_textbox_colour_hilight(uint8_t *record, int32_t v0,
                               int32_t v1, int32_t v2);
void ow_textbox_colour_focus(uint8_t *record, int32_t v0,
                             int32_t v1, int32_t v2);
void ow_textbox_colour_disable(uint8_t *record, int32_t v0,
                               int32_t v1, int32_t v2);
void ow_textbox_colour_cursor(uint8_t *record, int32_t v0,
                              int32_t v1, int32_t v2);

typedef struct {
    void (*assign)(void *dst, const void *src);
    int32_t (*measure)(void *text_obj);
} ow_textbox_text_ops;

void ow_textbox_set_text_48c8(uint8_t *record, const char *text,
                              const ow_textbox_text_ops *ops);
void ow_textbox_get_text_48f8(uint8_t *record, char *out,
                              const ow_textbox_text_ops *ops);

/* mission.c: local_player (0x435AF0) - returns the
 * current-player dword at 0x527C44. */
int32_t ow_local_player(const int32_t *current);

/* mission.c: the stat adders at 0x436764/0x436778/
 * 0x43678C/0x4367AC (the first is symboled
 * net_session_end_436764 from its call site) -
 * bounds-checked adds into the 8-entry dword tables
 * at 0x656D6C / 0x656D4C and the [a][b] matrices at
 * 0x656B4C / 0x656C4C (row stride 0x20). Index
 * checks are signed, exactly as dumped. */
void ow_stat_add_436764(int32_t index, int32_t value,
                        int32_t *table);
void ow_stat_add_436778(int32_t index, int32_t value,
                        int32_t *table);
void ow_stat_add_43678c(int32_t a, int32_t b, int32_t value,
                        int32_t *table);
void ow_stat_add_4367ac(int32_t a, int32_t b, int32_t value,
                        int32_t *table);

/* spt.c: the shared field-helper shapes behind the
 * 0x44AAxx/0x44E2xx colour families and their kin:
 * pack (v0&FF)|((v1&FF)<<8)|((u8 v2)<<16) at a field
 * (listbox fields 0x14234+index*4 for helpers at
 * 0x44AA18+index*0x24, listview 0xC4400+index*4 for
 * 0x44E240+index*0x24), the quad (four ints at
 * base..base+0xC plus latch 1 at base+0x10), the
 * 1-or-2 gated store, and the plain store. */
void ow_listbox_colour(uint8_t *record, int32_t index,
                       int32_t v0, int32_t v1, int32_t v2);

int32_t ow_spt_parse_textbox_attrs(uint8_t *control,
                                   int32_t keyword,
                                   const uint32_t *pic_table,
                                   const char *load_str,
                                   const uint8_t *ctable,
                                   const ow_spt_stream_ops *ops,
                                   void *stream,
                                   const ow_spt_pic_ops *pic_ops,
                                   uint32_t pcx_vtable,
                                   uint32_t tim_vtable);
int32_t ow_spt_parse_textbox_body(uint8_t *control, char *namebuf,
                                  const uint32_t *pic_table,
                                  const char *load_str,
                                  const uint8_t *ctable,
                                  const uint8_t *ktable,
                                  const ow_spt_stream_ops *ops,
                                  void *stream,
                                  const ow_spt_pic_ops *pic_ops,
                                  uint32_t pcx_vtable,
                                  uint32_t tim_vtable);

/* spt.c: spt_parse_scrollbar_attrs (0x495498) and its
 * body parser (0x495D1C). Attrs dispatch is a jump
 * table over ids 0x1B..0x3E: four picture sets at
 * +0x1A4/+0x204/+0x1C4/+0x1E4 (0x1E/0x21/0x22/0x23),
 * one focus picture at +0x26C/+0x270 (0x20, dir string
 * at focus_dir, game 0x523724) plus ints
 * +0x274/+0x278, single-int helpers 0x48AD1C (0x1B),
 * 0x48AF64 (0x29), 0x48AD24 (0x2A), 0x48B1F4 (0x3E),
 * int-pair helpers 0x48AD2C/AD3C/AF6C/B0E8
 * (0x38/0x39/0x3C/0x3D) and twelve colour-triple
 * helpers for the 0x27/28/2B-2E/30-32/34/35 range -
 * all helpers still by VA. The body loop has no
 * TEXT/PICTURE arms; ENDOBJECT runs scrollbar_finish
 * first. */
int32_t ow_spt_parse_scrollbar_attrs(uint8_t *control,
                                     int32_t keyword,
                                     const uint32_t *pic_table,
                                     const char *load_str_base,
                                     const char *focus_dir,
                                     const uint8_t *ctable,
                                     const ow_spt_stream_ops *ops,
                                     void *stream,
                                     const ow_spt_pic_ops *pic_ops,
                                     uint32_t pcx_vtable,
                                     uint32_t tim_vtable);
int32_t ow_spt_parse_scrollbar_body(uint8_t *control,
                                    char *namebuf,
                                    const uint32_t *pic_table,
                                    const char *load_str_base,
                                    const char *focus_dir,
                                    const uint8_t *ctable,
                                    const uint8_t *ktable,
                                    const ow_spt_stream_ops *ops,
                                    void *stream,
                                    const ow_spt_pic_ops *pic_ops,
                                    uint32_t pcx_vtable,
                                    uint32_t tim_vtable,
                                    const ow_spt_ctor_ops *ctor_ops);

/* spt.c: spt_parse_listbox_attrs (0x495E54) - a
 * 36-entry jump table over ids 0x19..0x3E: TEXT_AREA
 * quad (0x19), TEXT_MODE single (0x1A), STRING (0x1C:
 * listbox_refresh 0x44A880 then the string split at
 * '~' into 0x44AB94 per segment), TEXT_FILE (0x1D:
 * token to 0x44B9FC), four picture sets (0x1E/21/22/23
 * at +0x1A4/+0x204/+0x1C4/+0x1E4), FOCUS_PICTURE
 * (0x20) at +0x26C/+0x270 (dir string 0x523724) plus
 * ints, read-and-discard in the frame for 0x27/28/29,
 * twelve colour triples (0x44AA18..0x44AACC family),
 * scrollbar pairs/singles shared with #68, and the
 * 0x37 no-read call 0x44AA08(rec, 1); gap ids and
 * out-of-range return 0. */
/* spt.c: spt_parse_listbox_body (0x496824) - EDX
 * control, EBX token buffer, ECX stream. Head int to
 * [control], then the keyword loop (listbox attrs,
 * then common attrs). SCROLLBAR (0x0D) opens a nested
 * section on the scrollbar at control+0x142A8: its
 * own head int, scrollbar attrs then common attrs,
 * ENDOBJECT running scrollbar_finish, EOF or an
 * unhandled keyword falling back to the outer loop.
 * The outer ENDOBJECT calls listbox_refresh
 * (0x44A880, by VA; it reads EAX only) and succeeds;
 * EOF succeeds; an unhandled outer keyword fails. */
int32_t ow_spt_parse_listbox_body(uint8_t *control, char *namebuf,
                                  const uint32_t *pic_table,
                                  const char *load_str_base,
                                  const uint8_t *ctable,
                                  const uint8_t *ktable,
                                  const ow_spt_stream_ops *ops,
                                  void *stream,
                                  const ow_spt_pic_ops *pic_ops,
                                  uint32_t pcx_vtable,
                                  uint32_t tim_vtable,
                                  const ow_spt_ctor_ops *ctor_ops);

/* spt.c: spt_parse_listview_attrs (0x496A24, jump
 * table at 0x4969A8 over ids 0x19..0x37) and its body
 * parser (0x4972A4). Attrs mirror listbox's shapes at
 * listview offsets: TEXT_AREA quad to 0x44E1E4,
 * TEXT_MODE single to 0x44E3A8, PICTURE set at
 * +0xC4444, FOCUS_PICTURE at +0xC4468/+0xC446C (dir
 * string 0x523728) plus ints, read-and-discard cases
 * 0x27-0x29, colour triples to the 0x44E2xx/0x44E3xx
 * helpers, and the no-read 0x37 call to
 * 0x44E210(rec, 1). The body is the listbox shape
 * with listview attrs and listview_finish
 * (0x44E090, EAX only) on ENDOBJECT; the nested
 * SCROLLBAR section reads the scrollbar pointer at
 * control+0xC4464. */
/* spt.c: spt_parse_container_attrs (0x497428) -
 * PICTURE (0x1E) delegates to parse_pictures at
 * +0x13C; seven colour keywords (0x2B-0x2E, 0x30,
 * 0x31, 0x32) read three ints and pack
 * (v0&FF)|((v1&FF)<<8)|((v2&FF)<<16) into
 * +0x120/+0x124/+0x128/+0x12C/+0x130/+0x134/+0x138;
 * TRANSPARENT (0x37) calls 0x420708(control, 1)
 * reading nothing. */
/* spt.c: ow_button_ctor / ow_toggle_ctor - the
 * constructor bodies the container factory inlines
 * (no standalone game entries): label_ctor then the
 * class pointer (game 0x5270F8 / 0x5270C4), +0xCC = 1,
 * +0x111C = -1 and the +0x1120.. zero group; toggle
 * also zeroes the eight dwords at +0x1138.
 * spt_parse_container_body (0x49792C) is the child
 * factory: head int, then per keyword - SCROLLBAR
 * (0x0D) nests a scrollbar section on the EXISTING
 * scrollbar at control+0x142A8 ending in
 * scrollbar_finish; LABEL (0x05, 0x111C bytes),
 * BUTTON (0x06, 0x112C), TOGGLE (0x07, 0x1158),
 * TEXTBOX (0x09, 0x384), LISTBOX (0x0B, 0x142B4)
 * and LISTVIEW (0x0C, 0xC4480) allocate through
 * operator_new (0x4D91AC), construct (label/button/
 * toggle here, textbox/listbox/listview ctors still
 * by VA), run the child's body parser (label/button
 * inline loops add-and-continue on every exit), and
 * container_add the child. Other keywords go to
 * container attrs, then common attrs; ENDOBJECT
 * runs container_finish, EOF succeeds, an unhandled
 * keyword fails. On a failed allocation the original
 * still runs the body and container_adds NULL -
 * transcribed; the label/button/toggle ctors and
 * the listbox/listview/textbox bodies tolerate the
 * NULL record here only through their callees. */
typedef struct {
    uint32_t control;
    uint32_t label;
    uint32_t button;
    uint32_t toggle;
    uint32_t scrollbar;
    uint32_t listbox;
    uint32_t listview;
    uint32_t textbox;
    uint32_t pcx;
    uint32_t tim;
    const char *button_dir;
    const char *textbox_dir;
    const char *textbox_empty;
    const void *listbox_fn_table;
} ow_spt_vtables;

uint8_t *ow_button_ctor(uint8_t *record, uint32_t control_vtable,
                        uint32_t label_vtable,
                        uint32_t button_vtable);
uint8_t *ow_toggle_ctor(uint8_t *record, uint32_t control_vtable,
                        uint32_t label_vtable,
                        uint32_t toggle_vtable);
int32_t ow_spt_parse_container_body(uint8_t *control,
                                    char *namebuf,
                                    const uint32_t *pic_table,
                                    const char *load_str_base,
                                    const uint8_t *ctable,
                                    const uint8_t *ktable,
                                    const ow_spt_stream_ops *ops,
                                    void *stream,
                                    const ow_spt_pic_ops *pic_ops,
                                    const ow_spt_vtables *vt,
                                    const ow_spt_ctor_ops *ctor_ops);

int32_t ow_spt_parse_container_attrs(uint8_t *control,
                                     int32_t keyword,
                                     const uint32_t *pic_table,
                                     const char *load_str_base,
                                     const uint8_t *ctable,
                                     const ow_spt_stream_ops *ops,
                                     void *stream,
                                     const ow_spt_pic_ops *pic_ops,
                                     uint32_t pcx_vtable,
                                     uint32_t tim_vtable);

int32_t ow_spt_parse_listview_attrs(uint8_t *control,
                                    int32_t keyword,
                                    const uint32_t *pic_table,
                                    const char *load_str_base,
                                    const uint8_t *ctable,
                                    const ow_spt_stream_ops *ops,
                                    void *stream,
                                    const ow_spt_pic_ops *pic_ops,
                                    uint32_t pcx_vtable,
                                    uint32_t tim_vtable);
int32_t ow_spt_parse_listview_body(uint8_t *control, char *namebuf,
                                   const uint32_t *pic_table,
                                   const char *load_str_base,
                                   const uint8_t *ctable,
                                   const uint8_t *ktable,
                                   const ow_spt_stream_ops *ops,
                                   void *stream,
                                   const ow_spt_pic_ops *pic_ops,
                                   uint32_t pcx_vtable,
                                   uint32_t tim_vtable,
                                   const ow_spt_ctor_ops *ctor_ops);

/* spt.c: spt_parse_animation_body (0x498290),
 * spt_parse_object3d_attrs (0x4983A0) and
 * spt_parse_object19_body (0x4984D4, takes EDX
 * control, EBX namebuf, ECX stream like the other
 * standalone bodies). Animation: head int, name
 * token copied to +0xDC, "#n" resolving the frame
 * count to +0x2DC then loader 0x492B38(control, n),
 * else frame count then loader 0x492A6C(control);
 * its loop only handles common attrs. Object3d:
 * LOCATION (0x15) three ints <<5 to +0xDC..,
 * HEADING (0x17) three degree ints as
 * (v<<12)/360 words at +0xE8/+0xEA/+0xEC,
 * DRAWORDER (0x24) one int to +0xF0. Object19 body:
 * head int, u16 at +0xF4, then object3d attrs then
 * common attrs. */
int32_t ow_spt_parse_animation_body(uint8_t *control,
                                    char *namebuf,
                                    const uint8_t *ctable,
                                    const uint8_t *ktable,
                                    const ow_spt_stream_ops *ops,
                                    void *stream,
                                    const ow_spt_pic_ops *pic_ops);
int32_t ow_spt_parse_object3d_attrs(uint8_t *control,
                                    int32_t keyword,
                                    const uint8_t *ctable,
                                    const ow_spt_stream_ops *ops,
                                    void *stream);
int32_t ow_spt_parse_object19_body(uint8_t *control,
                                   char *namebuf,
                                   const uint8_t *ctable,
                                   const uint8_t *ktable,
                                   const ow_spt_stream_ops *ops,
                                   void *stream);

/* spt.c: spt_parse_transrot_attrs (0x498674) and
 * spt_parse_moveto_attrs (0x4987B8). transrot takes
 * DURATION (0x51: one int to +0x10 and +0x14) and
 * DELTAS (0x54: seven ints - xyz <<5 at +0x18..,
 * three angles as (v<<12)/360 at +0x24/+0x28/+0x2C,
 * seventh raw at +0x30). moveto answers only
 * LOCATION (0x15) with the same seven-int shape as
 * targets (+0x2C..+0x44) and +0x10 zeroed. */
int32_t ow_spt_parse_transrot_attrs(uint8_t *control,
                                    int32_t keyword,
                                    const uint8_t *ctable,
                                    const ow_spt_stream_ops *ops,
                                    void *stream);
int32_t ow_spt_parse_moveto_attrs(uint8_t *control,
                                  int32_t keyword,
                                  const uint8_t *ctable,
                                  const ow_spt_stream_ops *ops,
                                  void *stream);

/* spt.c: spt_pic_table_add (0x498E8C: loads the EDX
 * name through spt_load_picture into the next slot of
 * the table at 0xF850B8 counted at 0xF850B4, dir string
 * at 0x52372A, then bumps the count) and
 * spt_parse_runanimation_body (0x498C80: EDX control,
 * EBX token buffer, ECX stream, EAX screen - head
 * int, target-id resolution over the screen's control
 * pointer array at +0x150 (count at +0x14C, first
 * entry whose head dword matches, else NULL) into
 * +0x04, an int at +0x10, then LOCATION (0x15: two
 * ints to +0x1C/+0x20), START (0x39: one int through
 * the resolved target's +0x2E0), the byte flags
 * 0x52/0x53 at +0x14, and the 0x50 backdoor clearing
 * +0x08; ENDOBJECT and EOF return 1). */
typedef struct {
    uint32_t *table;      /* 0xF850B8 */
    int32_t *count;       /* 0xF850B4 */
    const char *dir;      /* 0x52372A */
} ow_pic_table_globals;

void ow_spt_pic_table_add(const char *name,
                          const ow_pic_table_globals *g,
                          const ow_spt_pic_ops *pic_ops,
                          uint32_t pcx_vtable, uint32_t tim_vtable);
int32_t ow_spt_parse_runanimation_body(uint8_t *screen,
                                       uint8_t *control,
                                       char *namebuf,
                                       const uint8_t *ctable,
                                       const uint8_t *ktable,
                                       const ow_spt_stream_ops *ops,
                                       void *stream);

/* spt.c: spt_parse_file (0x498EB4) - EAX Screen*,
 * EDX path; returns 1 after a successful parse (and
 * the background finalize + fclose), 0 when no open
 * succeeded. The path is tried as-is (mode at
 * 0x52372C), then under each search dir of the game
 * globals at 0xFA2B6C through path_join into a
 * 0x12C buffer (mode at 0x52372E, join result
 * ignored). The token loop dispatches on the
 * keyword table: DB (0) joins the dir at 0x523730
 * (plain copy when it starts '.') into screen+0x48;
 * TEXTURE_FILE (1) is ignored - its argument token
 * is read as a fresh keyword; IMAGE_FILE (2) is
 * pic_table_add; BACKGROUND (3) probes through the
 * stdcall indirect at [0x14106D4] and on success
 * assigns bg dir/name through [0x14106DC] into the
 * background record at screen+0x3B8 (+8 name,
 * +0x6C dir, +0xD4 = 1); CONTROLS (4) ORs the
 * comma-separated device bits (keyboard 1, pad1 2,
 * pad2 4, mouse 8, joystick 0x10, eyepoint 0x20)
 * into screen+0x3B4 via the fgetc/ungetc comma
 * peek - EOF before any name spins in the original
 * (transcribed). Control keywords allocate
 * (operator_new), construct, read the head int to
 * +0 and run a body: listbox/listview/animation/
 * container/runanimation (and the table-unreachable
 * id 0x13 through the 0x49858C object19 variant -
 * head int, words +0xF4/+0x100, object3d then
 * common attrs) call the standalone body cores;
 * label/button/toggle/textbox/scrollbar/slider/
 * textdisplay/movie/object3d/transrot/moveto/
 * playmovie run the loops the original inlines
 * (own attrs first where present, STRING (0x1C)
 * and PICTURE (0x1E) arms for the label family,
 * then common attrs; an unhandled keyword ENDS the
 * block). H/VSCROLLBAR append right after the ctor
 * with no head or attrs. Finished controls append
 * to screen+0x150 (count +0x14C, cap 0x78) and the
 * four small records (transrot/moveto/playmovie/
 * runanimation) to the second array at +0x334
 * (count +0x330, cap 0x20), even on EOF or an
 * unhandled exit; ENDSCRIPT (0x55) ends the loop
 * after the current token. The finalize runs when
 * the background name byte is nonzero and +0xD4 is
 * set: an already-loaded picture (+4) is released
 * through its class vtable (+8 with the bg record
 * in ECX, then +0 with EDX 2, re-reading the slot
 * between), the slot/count fields reset, then
 * load_picture(bgdir, bgname, bg+0) reloads it
 * (the original's ECX 1 there is a dead argument -
 * 0x490650 never reads ECX) and +4 = 1, +0xD4 = 0.
 * On a failed allocation the original still runs
 * the body and stores the head int through the NULL
 * record; here the ctor/stamps are skipped and the
 * body runs the same way (the live crash profile is
 * the game's, documented like #70). */
typedef struct {
    void *(*fopen_fn)(const char *path, const char *mode);
    void (*fclose_fn)(void *stream);   /* 0x4CF7E5 */
    int32_t (*time_now)(void);         /* 0x4CC318 */
    int32_t (*call_stack2)(uint32_t slot_va, void *dst,
                           const void *src);
    void (*bg_release_pic)(uint8_t *bg);
} ow_spt_file_ops;

typedef struct {
    const ow_ff_search_dirs *search; /* 0xFA2B6C overlay */
    const char *mode_first;          /* 0x52372C */
    const char *mode_search;         /* 0x52372E */
    const char *db_dir;              /* 0x523730 */
    const char *bg_dir;              /* 0x523732 */
    const char *empty_str;           /* 0x5236DC */
    const char *load_str_base;       /* 0x523702 */
    const char *button_load_str;     /* 0x52370A */
    const char *toggle_focus_dir;    /* 0x52370C */
    const char *scrollbar_focus_dir; /* 0x523724 */
    const ow_pic_table_globals *pic; /* table/count/dir */
    uint32_t textdisplay_vtable;     /* 0x52712C */
    uint32_t slider_vtable;          /* 0x527090 */
    uint32_t movie_vtable;           /* 0x52705C */
    uint32_t object3d_vtable;        /* 0x527028 */
    uint32_t object19_vtable;        /* 0x526FF4 */
    uint32_t anim_base_vtable;       /* 0x526F44 */
    uint32_t transrot_vtable;        /* 0x526FF0 */
    uint32_t moveto_vtable;          /* 0x526FEC */
    uint32_t playmovie_vtable;       /* 0x526FE8 */
    uint32_t runanim_vtable;         /* 0x526FE4 */
    uint32_t animation_vtable;       /* 0x526F48 */
    uint32_t container_vtable;       /* 0x5257E0 */
    uint32_t hscrollbar_vtable;      /* 0x526DE0 */
    uint32_t vscrollbar_vtable;      /* 0x526DAC */
} ow_spt_file_globals;

/* spt.c: label_set_text (0x491818) - EAX label,
 * EDX text (NULL jumps straight to the final display
 * call). Copies the string to +0xDC (unbounded in the
 * game, bounded to the 0x1000 field here), sets
 * +0x1114/+0x10F0, then measures every
 * '~'-separated line through the display/font helpers
 * bundled as measure_begin/seg/end here: begin wraps
 * 0x4EFA68 + font grab 0x48D85C(1) filling fields[4]
 * like the game's [esp+0x1000..] locals (fields[0]
 * per-line width out, fields[1] height base,
 * fields[3] font handle), seg wraps the extent call
 * at [0x1410218] and returns the line width, end
 * wraps the release at [0x141022C] (skipped by the
 * game when the handle is 0 - the adapter keeps that
 * condition) and the final 0x4EFA7C. The control then
 * grows (never shrinks) to width = max line width,
 * height = tilde-count*15 + fields[1]. The game's
 * two discarded strlen calls are not reproduced. */
typedef struct {
    int32_t (*measure_begin)(uint8_t *control, int32_t fields[5]);
    int32_t (*measure_seg)(uint8_t *control, int32_t fields[5],
                           const char *seg, int32_t len);
    void (*measure_end)(uint8_t *control, int32_t fields[5]);
} ow_label_text_ops;

void ow_label_set_text(uint8_t *control, const char *text,
                       const ow_label_text_ops *ops);

/* spt_parse_file (see the ow_spt_file_ops comment above). */
int32_t ow_spt_parse_file(uint8_t *screen, const char *path,
                          const uint8_t *ctable,
                          const uint8_t *ktable,
                          const ow_spt_stream_ops *ops,
                          const ow_spt_pic_ops *pic_ops,
                          const ow_spt_ctor_ops *ctor_ops,
                          const ow_spt_vtables *vt,
                          const ow_label_text_ops *label_ops,
                          const ow_spt_file_ops *file_ops,
                          const ow_spt_file_globals *g);

/* spt.c: shell_screen_load (0x49BA44) - EAX Screen*,
 * EDX .spt path, EBX event handler; returns the
 * parse result normalized to 1/0. Stamps the fresh
 * screen (the 0x47ADC0 constant 0x748534 at +0/+4,
 * -1000 at +0x30/+0x34, 640/480 at +0x40/+0x44,
 * control/anim counts zeroed, +0x20 = 0x3C,
 * +0x24/+0x490 = -1), resets the pic count (through
 * the file globals' pic count) and the dword at
 * 0xF8524C, runs the display-setup call cluster
 * (0x4E7B2C with EDX 0x7F02, 0x4E08D4, 0x4CC9E0,
 * 0x4E1444, 0x4E13A0 with ECX 0xFF, 0x4EDD6C and
 * 0x4EDC6C for indices 0/1/2, 0x4EDDE4 with 0x20s -
 * all by VA, none mapped yet), parses the script,
 * and on success installs the handler at +0x494 and
 * clears the byte at +0x498. The setup calls go
 * through exactly-matched __watcall shapes instead
 * of the shared 5-stack-word regs9 caller: Watcom
 * __watcall callees clean their own stack args, so
 * the plain-ret setup functions take call_regs4
 * (no stack words), 0x4EDD6C (ret 4) takes
 * call_regs4_s1, and 0x4E1444 (ret 0x18: EAX index
 * plus six stack words, EDX/EBX/ECX never read)
 * takes call_eax_stack6 with the six values in
 * memory order. */
typedef struct {
    int32_t (*call_regs4)(uint32_t va, ow_cb_args *args);
    int32_t (*call_regs4_s1)(uint32_t va, ow_cb_args *args);
    int32_t (*call_eax_stack6)(uint32_t va, int32_t eax_val,
                               const int32_t vals[6]);
} ow_screen_load_ops;

typedef struct {
    uint32_t *unknown_f8524c; /* zeroed; 0xF8524C */
    uint32_t display_ptr;     /* 0x748534, from 0x47ADC0 */
} ow_screen_load_globals;

int32_t ow_shell_screen_load(uint8_t *screen, const char *path,
                             const void *handler,
                             const uint8_t *ctable,
                             const uint8_t *ktable,
                             const ow_spt_stream_ops *ops,
                             const ow_spt_pic_ops *pic_ops,
                             const ow_spt_ctor_ops *ctor_ops,
                             const ow_spt_vtables *vt,
                             const ow_label_text_ops *label_ops,
                             const ow_spt_file_ops *file_ops,
                             const ow_spt_file_globals *g,
                             const ow_screen_load_ops *sl_ops,
                             const ow_screen_load_globals *sg);

int32_t ow_spt_parse_listbox_attrs(uint8_t *control,
                                   int32_t keyword,
                                   const uint32_t *pic_table,
                                   const char *load_str_base,
                                   const uint8_t *ctable,
                                   const ow_spt_stream_ops *ops,
                                   void *stream,
                                   const ow_spt_pic_ops *pic_ops,
                                   uint32_t pcx_vtable,
                                   uint32_t tim_vtable);

int32_t ow_spt_parse_slider_attrs(uint8_t *control,
                                  int32_t keyword,
                                  const uint32_t *pic_table,
                                  const char *load_str_base,
                                  const uint8_t *ctable,
                                  const ow_spt_stream_ops *ops,
                                  void *stream,
                                  const ow_spt_pic_ops *pic_ops,
                                  uint32_t pcx_vtable,
                                  uint32_t tim_vtable);

void ow_spt_parse_pictures(uint8_t *picset, char *namebuf,
                           const uint32_t *pic_table,
                           const char *load_str_base,
                           const uint8_t *ctable,
                           const ow_spt_stream_ops *ops,
                           void *stream,
                           const ow_spt_pic_ops *pic_ops,
                           uint32_t pcx_vtable,
                           uint32_t tim_vtable);


/* spt.c: the Watcom atoi at 0x4F396B (397 call sites; it reads every
 * integer in the shell scripts). Skips ctype-bit-2 whitespace, takes
 * one optional sign, accumulates digits (bit 0x20) with 32-bit wrap,
 * negates when the sign was '-'. No digits gives 0. */
int32_t ow_atoi(const uint8_t *ctable, const char *s);

/* crt.c: Watcom library clones - strcmp (0x4CEF20, returns exactly
 * -1/0/1), strrchr (0x4CEEFB, matches the terminating NUL too) and
 * strncpy (0x5000D6, zero-pads, returns dst). */
/* tpc.c: tpc_load (0x4D3BE8). The texture table mirrors g_textures
 * (512 entries of 0x30 bytes at 0x12888F8) and its four counters
 * (0x128E8F8 count, 0x128E8FC flag-0x20 count, 0x128E900 converted
 * count, 0x128E904 next slot); on the 32-bit hook build the struct
 * offsets are the game's, which the tests assert. append==0 clears
 * the table first and returns the file timestamp, otherwise returns
 * the first slot used; -1 for bad magic/version. The OS/renderer
 * queries are injected: free_tracked releases the tracked palette
 * allocations (0x4FEE5C), d3d_enabled/display_565 mirror 0x4E729C /
 * 0x4E7C28 (byte results), convert_palette is 0x4FEE24. */
typedef struct {
    const uint8_t *pixels;     /* +0x00 */
    uint32_t width;            /* +0x04: pixels (TIM words x 2, u16) */
    uint32_t height;           /* +0x08 */
    void *palette;             /* +0x0C: 256 x u16, or converted copy */
    uint32_t see_through;      /* +0x10: TIM flag 0x10 as 0/1 */
    uint32_t palette_converted;/* +0x14 */
    uint32_t convert_pending;  /* +0x18: starts !flag0x20, moves to owner */
    uint32_t own_palette;      /* +0x1C */
    uint32_t pixel_mode;       /* +0x20: flags & 3, or 9 after 565 conv. */
    uint32_t palette_owner;    /* +0x24: global slot of palette owner */
    uint32_t flag_40;          /* +0x28: raw flags & 0x40 */
    uint32_t flag_80;          /* +0x2C: raw flags & 0x80 */
} ow_texture; /* 0x30 bytes */

typedef struct {
    void (*free_tracked)(void);
    int32_t (*d3d_enabled)(void);
    int32_t (*display_565)(void);
    void *(*convert_palette)(void *palette);
} ow_tpc_ops;

int32_t ow_tpc_load(ow_texture *table, int32_t *count,
                    int32_t *flag20_count, int32_t *converted_count,
                    int32_t *next_slot, const uint8_t *data,
                    int32_t append, const ow_tpc_ops *ops);

/* world.c: file_read_into (0x4CE6C8) and world_load_ramps
 * (0x4EC994). open_file is the unified open at 0x4CE158 (still
 * original): it forwards prompt/allow_type5/stack_flag, writes the
 * file size through the pointer and returns the handle or
 * (uintptr_t)-1; the returned handle is an ff slot when the current
 * archive served the file, an OS handle otherwise - the core tells
 * them apart exactly like the original, by re-reading *current and
 * *current_flag at the read and again at the close. read_file and
 * close_file are the OS side (ReadFile/CloseHandle in the proxy). */
typedef struct {
    uintptr_t (*open_file)(const char *path, uint32_t *size_out,
                           int32_t prompt, int32_t allow_type5,
                           int32_t stack_flag);
    uint32_t (*read_file)(uintptr_t handle, void *buf, uint32_t size);
    void (*close_file)(uintptr_t handle);
} ow_file_ops;

/* world.c: path_split_dir_name (0x4CE0A4) and the unified
 * file_open (0x4CE158). file_open tries the current archive under
 * the path's basename first (setting *current_flag 1, or 0 on the
 * miss), then CreateFile direct and through the search dirs
 * (parallel type array; type 5 skipped unless allow_type5), with
 * insert-disc prompting on total failure when prompt is set:
 * message 0x13 twice, then 0x14/0x15 (by stack_flag) until it
 * answers 2. Silent -1 (size 0) when stack_flag is 0, otherwise
 * the insert_disc dialog runs and the size comes from GetFileSize
 * on the failed handle, exactly as the original leaves it. */
void ow_path_split(const char *path, char *dir_out, char *name_out);

typedef struct {
    uintptr_t (*create_file)(const char *path);
    uint32_t (*file_size)(uintptr_t handle);
    int32_t (*prompt_missing)(int32_t which, const char *path);
    void (*insert_disc)(void);
} ow_open_ops;

uintptr_t ow_file_open(const char *path, uint32_t *size_out,
                       int32_t prompt, int32_t allow_type5,
                       int32_t stack_flag, const ow_open_ops *ops,
                       ow_ff_archive *current, uint32_t *current_flag,
                       const ow_ff_search_dirs *search,
                       const int32_t *search_types);

int32_t ow_file_read_into(void *buf, const char *path,
                          int32_t prompt, int32_t allow_type5,
                          int32_t stack_flag,
                          const ow_file_ops *ops,
                          ow_ff_archive **current, uint32_t *current_flag);

/* ff.c: file_set_buffer (0x4CE038) - stores the
 * scratch buffer pointer (EAX) at 0xFA3470 and its
 * size (EDX) at 0xFA3474, EAX returned unchanged. */
typedef struct {
    int32_t *buffer_slot; /* 0xFA3470 */
    int32_t *size_slot;   /* 0xFA3474 */
} ow_file_buffer_globals;

int32_t ow_file_set_buffer(int32_t buffer, int32_t size,
                           const ow_file_buffer_globals *g);

/* world is the EAX world struct (counts at +0xB540/+0xB544/+0xB548);
 * world_data is *g_world (0x656B48), receiving the fixed-size group
 * and ramp copies. fatal(which) does not return in the game (message
 * then exit(-1)); the core returns after it for testability. */
enum {
    OW_RAMP_ERR_GROUP_MAGIC = 0,
    OW_RAMP_ERR_GROUP_VERSION,
    OW_RAMP_ERR_GROUP_COUNT,
    OW_RAMP_ERR_RAMP_MAGIC,
    OW_RAMP_ERR_RAMP_VERSION,
    OW_RAMP_ERR_RAMP_COUNT
};

typedef struct {
    int32_t (*read_into)(void *buf, const char *path);
    void (*fatal)(int32_t which);
} ow_world_ops;

void ow_world_load_ramps(uint8_t *world, uint8_t *world_data,
                         const char *gpc_path, const char *rpc_path,
                         const uint8_t *file_buffer,
                         const ow_world_ops *ops);

/* world.c: the fog setters (fog_set_enabled 0x4E7DB4,
 * fog_set_colour 0x4E7DF0 with getters at 0x4E7E84/0x4E7EA0,
 * fog_set_range 0x4E7EA8, fog_set_factors 0x4E7F2C). Each stores
 * its state (colour bytes at 0x52D2A8 with the packed dword at
 * 0x52D2AC, factor mean at 0x52D2B4, last range at 0x1353048),
 * then calls the software sink when the mode query 0x4F0A24
 * returns 0, or the software sink plus the Direct3D updates
 * (on the display device) when it does not. fog_set_factors
 * stores (x+y+z) * (1/6) as the mean that later range calls
 * divide by. The float-to-int step uses the 0x4CDF84 rounding
 * (round to nearest, ties to even). */
typedef struct {
    uint8_t *fog_colour;   /* 0x52D2A8: r, g, b, pad; dword view
                              is g_fogColour at 0x52D2AC-4 */
    float *fog_mean;       /* 0x52D2B4 */
    float *fog_range;      /* 0x1353048 */
    int32_t display;       /* 0x1353B38 as a value (EAX) */
} ow_fog_globals;

typedef struct {
    int32_t (*render_mode)(void); /* 0x4F0A24; core tests != 0 */
    int32_t (*call_regs)(uint32_t va, ow_cb_args *args);
} ow_fog_ops;

void ow_fog_set_enabled(int32_t on, const ow_fog_globals *g,
                        const ow_fog_ops *ops);
void ow_fog_set_colour(int32_t r, int32_t gg, int32_t b,
                       const ow_fog_globals *g,
                       const ow_fog_ops *ops);
void ow_fog_get_colour(uint8_t *r, uint8_t *gg, uint8_t *b,
                       const ow_fog_globals *g);
uint32_t ow_fog_get_colour_dword(const ow_fog_globals *g);
void ow_fog_set_range(float range, const ow_fog_globals *g,
                      const ow_fog_ops *ops);
void ow_fog_set_factors(float x, float y, float z,
                        const ow_fog_globals *g,
                        const ow_fog_ops *ops);

/* world.c: settings_load (0x46D580), settings_save (0x46D6B8,
 * previously guessed settings_reapply) and the detail levels
 * (0x46D7A8/0x46D844/0x46D8D8, stored values 2/1/0). Load reads
 * Delta Side / Detail Level / Resolution Index / Fog Enabled
 * under HKLM through the registry helpers (defaults 0/0/
 * modecount-1/1), applies the resolution (0x4EED00 count,
 * 0x4EED0C select, 0x4E11B0 with the delta side), runs the
 * detail level for the stored value, and gates fog on the
 * world fog byte AND Fog Enabled; returns 1 when the key will
 * not open. Save writes the mode-table value (0x4E1194) into
 * Delta Side, then the 12-byte Menu Options blob and the four
 * dwords (Resolution Index from the display struct's first
 * dword). Each detail level stores its value, pushes three
 * render flags, the LOD divisor (2248, or 4095 at full), two
 * more flags, the far value (5000/7500/10000), then the fog
 * range and clip range scaled by 0.5/0.75/1 (the last
 * unscaled, clip through the same rounding as fog). */
typedef struct {
    uint8_t *world;           /* 0x9FF620 */
    int32_t *delta_side;      /* 0x7207E4 */
    int32_t *detail_level;    /* 0x7207E8 */
    int32_t *fog_enabled;     /* 0x7207EC */
    int32_t display;          /* 0x1353B38 as a value (EAX) */
    int32_t *display_first;   /* dword at 0x1353B38 */
    void *reg_key;            /* adapter scratch (8+ bytes) */
} ow_settings_globals;

typedef struct ow_create_ops ow_create_ops;

typedef struct {
    void (*call0)(uint32_t va);
    int32_t (*call_regs)(uint32_t va, ow_cb_args *args);
    void (*reg_init_key)(void *key);
    int32_t (*reg_open_hklm)(void *key);
    int32_t (*reg_read)(void *key, const char *name, int32_t *out);
    void (*reg_write_dword)(void *key, const char *name,
                            int32_t value);
    void (*reg_write_menu_options)(void *key, const void *data,
                                   int32_t size);
    void (*reg_close)(void *key);
    void (*fog_set_enabled)(int32_t on);
    void (*fog_set_range)(float range);
} ow_settings_ops;

int32_t ow_settings_load(const ow_settings_globals *g,
                         const ow_settings_ops *ops);
int32_t ow_settings_save(const ow_settings_globals *g,
                         const ow_settings_ops *ops);
void ow_detail_level_0(const ow_settings_globals *g,
                       const ow_settings_ops *ops);
void ow_detail_level_1(const ow_settings_globals *g,
                       const ow_settings_ops *ops);
void ow_detail_level_2(const ow_settings_globals *g,
                       const ow_settings_ops *ops);

/* world.c: the ground-query cluster - world_group_at (0x4EC14C),
 * world_ground_at (0x4EBFEC) and the ramp surface helpers they run
 * (0x4EC378/0x4EC614 rectangles and triangles, 0x4EC6B4/0x4EC868
 * annular sectors). world is the raw world struct (groups at
 * +0x9C40, counts at +0xB540/+0xB548); the ground query is the raw
 * query record (point +0, previous point +0xC, outputs at +0x18).
 * atan_table is the game's table at 0x52D7A4. */
int32_t ow_world_group_at(const uint8_t *world, const int32_t point[3]);
int32_t ow_ramp_height_rect(const uint8_t *ramp, int32_t u, int32_t v);
int32_t ow_ramp_height_annular(const uint8_t *ramp, int32_t radius,
                               int32_t angle);
int32_t ow_world_ground_at(uint8_t *world, uint8_t *query,
                           const int16_t *atan_table);

/* heightfield.c: heightfield_point_test (0x50EE30). node is the
 * opcode-15 node (grid pointer at +4); grid layout: +4/+8 extents,
 * +0xC/+0x10 origin (i32), +0x18/+0x1A cell shifts, +0x19/+0x1B
 * diagonal sub-shifts, +0x1C flags (bit 0 = second layer), cells at
 * +0x20 with stride 0x14 (0x28 two-layer). point is node-local
 * (x, y used); shift is the caller's coordinate shift (BL). Writes
 * the containing triangle's plane (4 x i16) per layer and returns 1,
 * or 0 when outside or a needed triangle is absent. */
int32_t ow_heightfield_point_test(const uint8_t *node,
                                  const int32_t point[3], int32_t shift,
                                  int16_t out1[4], int16_t out2[4]);

/* heightfield.c: heightfield_cell_ray_test (0x4CB48C). Works
 * entirely on the ray scratch block at 0xF8FF94: cell ptr +4,
 * int bounds +8..+0x14, outs t +0x18 / hit cell +0x1C, the
 * 8 floats at +0x2C.. (two endpoints and the u/v step pair),
 * grid ptr +0x50. Each present triangle (flag bit 0 at +6 /
 * +0xE) evaluates dot(normal, point) + h*4096 at both endpoints
 * to get A and B. A < 0 or B >= 0 misses.
 * t = A/(A-B) maps to cell-local u/v (fistp rounding), bounds
 * and the shifted diagonal test decide, and a hit records the
 * triangle base and t. The second layer (grid +0x1C bit 0,
 * cell +0x14) tries its second triangle if its first misses or
 * is absent, and replaces the hit when nearer or equal.
 * Returns 1 on any hit. */
int32_t ow_heightfield_cell_ray_test(uint8_t *ray);

/* 0x4C85DC uses the margin at 0xF8D390. Tangency is a miss.
 * 0x4CBAFC clips both XYZ endpoints to the XY grid in place. */
int32_t ow_segment_sphere_test(const int32_t center[3], int32_t radius,
                               const int32_t start[3], const int32_t end[3],
                               int32_t padding);
int32_t ow_clip_grid_segment(int32_t start[3], int32_t end[3],
                             int32_t xmin, int32_t xmax,
                             int32_t ymin, int32_t ymax);

/* heightfield.c: hierarchy_raycast (0x4C8FD0, ret 0xC). Casts
 * the fixed-point segment p_ebx -> p_ecx against the node
 * hierarchy: transforms into node space (mat3 at node+0xB4,
 * origin dwords +0xEC..), normalizes the direction to 4.12 by
 * the truncated integer length (kept at scratch+4), walks the
 * 0x4C6990 sphere queue, clips per node-type (jump table at
 * 0x4C8F90 on the child record type byte), DDAs heightfield
 * grids through ow_heightfield_cell_ray_test, and leaves the
 * outcome in the result block at 0xF8D360 (returned). Scratch
 * starts at 0xF8F944 and includes the 0x54-byte cell test at +0x650. */
typedef struct {
    uint8_t *result;  /* 0xF8D360 */
    uint8_t *scratch; /* 0xF8F944 */
    const uint8_t **node_cur_a; /* 0xF90018 (0x4CC834) */
    const uint8_t **node_cur_b; /* 0xF90014 (0x4CC82C) */
    int32_t *scale_52d218;      /* 0x52D218 (0x4DF86C) */
} ow_raycast_globals;

typedef struct {
    void (*call0)(uint32_t va);
    int32_t (*call_regs)(uint32_t va, ow_cb_args *args);
} ow_raycast_ops;

int32_t ow_hierarchy_raycast(int32_t a0, const int32_t *p_ebx,
                             const int32_t *p_ecx,
                             const uint8_t *node, int32_t st0,
                             int32_t st1, const ow_raycast_globals *g,
                             const ow_raycast_ops *ops);

/* walk.c: hierarchy_walk_named (0x4DFCE4). The walker state mirrors
 * the game globals: the explicit stack (0x18-byte frames at
 * 0x12D6C74, depth at 0x12D6C78) and the matrix stack (0x30-byte
 * entries at 0x12D6C7C, root transform dwords at 0x12D6C80 and the
 * identity at 0x52D224). mesh_fixup is 0x4E59C8, register_ptr
 * 0x4DF970, set_global_matrix 0x4C5500 (feeds ow_mat3_mul_global's
 * global), all bound by address in the proxy. The callback matches
 * the game's EBX callback: (id, node, world pos, last group node). */
typedef struct {
    const uint8_t *node;
    int32_t state;     /* matrix-stack index */
    int32_t pos[3];
    int32_t shift;
} ow_walk_frame; /* 0x18 bytes */

typedef void (*ow_walk_callback)(int32_t id, const uint8_t *node,
                                 const int32_t world_pos[3],
                                 const uint8_t *group_ctx);

typedef struct {
    ow_walk_frame *stack;
    int32_t *depth;
    int32_t *matrix_stack;
    const int32_t *root_matrix;
    const int32_t *identity;
    const int32_t *global_matrix;
    void (*mesh_fixup)(const uint8_t *node);
    void (*register_ptr)(const uint8_t *node);
    void (*set_global_matrix)(const int32_t *m);
} ow_walk_state;

void ow_hierarchy_walk_named(const uint8_t *root, int32_t root_shift,
                             ow_walk_callback callback, ow_walk_state *st);

/* dpc.c: dpc_fixup (0x4DD470) and mesh_relocate_textures
 * (0x4DD9C0). Pointers are the game's 32-bit addresses: a field p
 * becomes load_base + ((p - file_base) >> 2 << 2). queue is the
 * game's worklist array (0x12B2840, u32 node addresses); load_base
 * is the value of the global at 0x12B3970. Nodes already carrying
 * the 0xFE visited mark in byte +1 are skipped. */
void ow_mesh_relocate_textures(uint8_t *mesh, uint32_t slot);
void ow_dpc_fixup(uint32_t first_node, uint32_t file_base,
                  uint32_t load_base, uint16_t texture_slot,
                  uint32_t *queue);

/* model.c: render_set_shift (0x4DF84C: store to the global at
 * 0x52D218, then notify 0x4EB5DC, 0x505608, 0x50EDBC in order) and
 * model_dpc_setup (0x422170). The setup's part helpers
 * (part_alloc 0x4CC988 + init 0x4CC850, part_link 0x4CC83C,
 * part_register 0x435970, part_set_node 0x4CC9D0) and bad_file
 * dialog (0x4D9980) are ops; fixup/walk ops take the relocated
 * root so the proxy can bind the replacements from entries 19/20. */
typedef struct {
    void (*notify_a)(int32_t shift);
    void (*notify_b)(int32_t shift);
    void (*notify_c)(int32_t shift);
} ow_shift_ops;

void ow_render_set_shift(int32_t *shift_global, int32_t shift,
                         const ow_shift_ops *ops);

typedef struct {
    void (*bad_file)(void);
    void (*set_shift)(int32_t shift);
    void *(*part_alloc)(void);
    void (*part_link)(void *part);
    void (*part_register)(void *part);
    void (*part_set_node)(void *part, uint32_t node_addr);
    void (*fixup)(uint8_t *root, uint32_t file_base, uint16_t slot);
    void (*walk)(uint8_t *root, int32_t shift);
} ow_model_ops;

/* model.c: object_create (0x42244C), ctf_flag_create
 * (0x422754), cyball_create (0x422CFC). All append to the
 * 12-byte record table at 0x647578 under the count at
 * 0x6476F8 (max 0x20, else -1): part_alloc, part_link_head,
 * type dword, node+0xC field (0, or the flag index for blue),
 * position at node+0xEC.., angle words at +0xE4.. through
 * angles_to_matrix, and the record's third dword cleared.
 * The flag and cyball variants first stash position/angles in
 * their dedicated blocks (0x6476FC/0x647714, 0x647724 slots;
 * 0x64772C.. with the 0xA words and last-index at 0x647748). */
typedef struct {
    uint8_t *records;     /* 0x647578, 12 bytes each */
    int32_t *count;       /* 0x6476F8 */
    uint8_t *flag_block;  /* 0x6476FC */
    uint8_t *cyball_block;/* 0x64772C */
} ow_obj_globals;

typedef struct {
    void *(*part_alloc)(void);       /* 0x4CC988 */
    void (*part_link_head)(void *part); /* 0x4CC83C */
    int32_t (*call_regs)(uint32_t va, ow_cb_args *args);
} ow_obj_ops;

int32_t ow_object_create(int32_t type, const int32_t *pos,
                         const uint16_t *angles,
                         const ow_obj_globals *g,
                         const ow_obj_ops *ops);
int32_t ow_ctf_flag_create(int32_t index, const int32_t *pos,
                           const uint16_t *angles,
                           const ow_obj_globals *g,
                           const ow_obj_ops *ops);
int32_t ow_cyball_create(const int32_t *pos,
                         const uint16_t *angles,
                         const ow_obj_globals *g,
                         const ow_obj_ops *ops);

void ow_model_dpc_setup(uint8_t *data, uint32_t texture_slot,
                        const ow_model_ops *ops);

/* model.c: environment_dpc_setup (0x4209A0). The EAX argument is
 * only compared against 0x33847421 (signed) to decide whether the
 * header field at +0x1C is relocated and handed to extra_setup
 * (0x4DFA10). pre_setup runs the four subsystem resets
 * (0x431DEC/0x431C58/0x416E70/0x41D6E0); load_env is 0x4DD428 and
 * returns the loaded environment .dpc, whose pointer and base go
 * to the globals at 0x64752C/0x647530. Parts created here also
 * get field +0xF4 = 0xFFF06000. Texture slot is always 0. */
typedef struct {
    void (*pre_setup)(void);
    uint8_t *(*load_env)(void);
    void (*extra_setup)(uint8_t *extra);
    void (*set_shift)(int32_t shift);
    void *(*part_alloc)(void);
    void (*part_link)(void *part);
    void (*part_register)(void *part);
    void (*part_set_node)(void *part, uint32_t node_addr);
    void (*fixup)(uint8_t *root, uint32_t file_base, uint16_t slot);
    void (*walk)(uint8_t *root, int32_t shift);
} ow_env_ops;

void ow_environment_dpc_setup(int32_t arg, uint8_t **env_data,
                              uint32_t *env_base,
                              const ow_env_ops *ops);

/* envcb.c: the per-id environment walk callback at 0x420B00.
 * It is a 139-arm dispatch on the node special id over ~45 game
 * callees; the core expresses every call site in register terms
 * (ow_cb_args: eax/edx/ebx/ecx plus up to two stack words, eax
 * returned) and the proxy's single call op trampolines each
 * callee by address with its true arity. env_loaded_flag is the
 * dword at 0x647528, mission_global the one at 0xA045A4. The
 * 0x490388 gate runs first and a nonzero result skips the node. */
struct ow_cb_args {
    int32_t eax, edx, ebx, ecx;
    int32_t stack[5];
};

/* batch 131: wide variant for the 10-stack-word call to
 * 0x5081B4 from texture_upload (ow_regs14_neutral). */
struct ow_cb_args10 {
    int32_t eax, edx, ebx, ecx;
    int32_t stack[10];
};

typedef struct {
    int32_t (*call)(uint32_t va, ow_cb_args *args);
    uint32_t *env_loaded_flag;
    const uint32_t *mission_global;
} ow_envcb_ops;

void ow_env_callback(int32_t id, const uint8_t *node,
                     const int32_t world_pos[3],
                     const ow_envcb_ops *ops);

/* parts.c: the structure-part pool (part_alloc 0x4CC988 +
 * part_init 0x4CC850, part_link_head 0x4CC83C, part_set_node
 * 0x4CC9D0, part_register 0x435970, part_table_add 0x4843DC).
 * Globals: pool 0xF90024 / count 0xFA1CF4 (196 x 372 bytes),
 * template 0x52CED0, list-global source 0xF90018, head 0xF90014,
 * unit list 0x64AC38 counted in the high word of the dword at
 * 0x64AC32, structure-part table 0xA0387C counted by the byte at
 * 0xA038FC (read sign-extended). state_slot_base is the address
 * value at 0x1353964 that 0x4EE354(0) yields. ow_part_set_field_c
 * is the 0x4CCA30 setter ([part+0xC] = zero-extended byte). */
typedef struct {
    uint8_t *pool;
    int32_t *pool_count;
    const int32_t *part_template;
    const uint32_t *list_global;
    uint32_t state_slot_base;
    void **list_head;
    void **unit_list;
    uint32_t *unit_count_dword;
    void **part_table;
    uint8_t *part_table_count;
} ow_part_state;

void ow_part_init(uint8_t *part, const int32_t *part_template,
                  uint32_t list_global, uint32_t state_slot);
void *ow_part_alloc(const ow_part_state *st);
void ow_part_link_head(const ow_part_state *st, void *part);
void ow_part_set_node(void *part, uint32_t node_addr);
void ow_part_register(const ow_part_state *st, void *part);
void ow_part_table_add(const ow_part_state *st, const uint8_t *node);
void ow_part_set_field_c(void *part, uint32_t byte_value);

/* mission.c: mission_alloc_buffer/free_buffer (0x48288C/0x48289C,
 * over the runtime malloc/free as ops), mission_read_file
 * (0x482810; read_into runs with the game's 1/1/1 words),
 * the six path builders after mission_load_world (fixed output
 * buffers are parameters here), and mission_load_world itself
 * (0x48B378: MPGDI world-handle lifetime, not a loader - arg 0
 * creates via mpgdi_a, arg 1 tears down and rebuilds). */
typedef struct {
    uint8_t *(*alloc)(uint32_t size);
    void (*free_mem)(void *p);
    int32_t (*read_into)(void *buf, const char *path);
    int32_t (*net_active)(void);
} ow_mission_ops;

void ow_mission_alloc_buffer(uint8_t **file_slot,
                             const ow_mission_ops *ops);
void ow_mission_free_buffer(uint8_t **file_slot,
                            const ow_mission_ops *ops);
int32_t ow_mission_read_file(const char *name, int32_t is_net,
                             uint8_t **file_slot, int32_t *size_slot,
                             const ow_mission_ops *ops);
char *ow_mission_path_gpc(char *dst, const char *name);
char *ow_mission_path_rpc(char *dst, const char *name);
char *ow_mission_path_wf(char *dst, const char *name,
                         const ow_mission_ops *ops);
char *ow_mission_path_bfg(char *dst, const char *name,
                          const ow_mission_ops *ops);
char *ow_mission_path_dbfg(char *dst, const char *name,
                           const ow_mission_ops *ops);
char *ow_mission_path_fbfg(char *dst, const char *name,
                           const ow_mission_ops *ops);

typedef struct {
    uint32_t (*get_context)(void);
    uint32_t (*mpgdi_a)(uint32_t ctx, uint32_t arg);
    uint32_t (*mpgdi_b)(uint32_t ctx);
    void (*mpgdi_c)(uint32_t handle, int32_t flag);
    void (*mpgdi_d)(uint32_t ctx, uint32_t handle);
} ow_mission_world_ops;

void ow_mission_load_world(int32_t arg, uint32_t *world_handle,
                           const ow_mission_world_ops *ops);

/* mission.c: mission_load (0x482C30) - header + environment only.
 * Reads from the loaded .mis bytes (g_missionFile in the game)
 * after mission_reset_state (0x482B54, an op). Version must be
 * "Mission Builder v1.8" (reported 8 internally) or v1.9 (9);
 * anything else loads string 0x6E8C and shows it, returning 0.
 * String copies go through the stack buffer with the extension
 * stripped at the last '.' for the file-name fields, exactly as
 * the original's strncpy/strrchr sequence leaves them. The 5
 * garbage bytes the original copies after game_options (a
 * spilled-byte struct read) are not reproduced: only the byte
 * itself is stored. */
typedef struct {
    char *title;              /* 0xA01988 */
    int32_t *multiplayer;     /* 0xA01904 */
    char *default_codename;   /* 0xA01908 */
    int32_t *max_players;     /* 0xA01A08 */
    int32_t *game_type;       /* 0xA01A0C */
    uint8_t *game_options;    /* 0xA01A10 (byte) */
    int32_t *tech_level;      /* 0xA01A14 */
    char *environment_file;   /* 0x9FF620 */
    int32_t *model_file_count;/* 0x9FF75C */
    char *model_names;        /* 0x9FF764, stride 0x12C */
    int32_t *unit_file_count; /* 0x9FF760 */
    char *unit_names;         /* 0xA000C4, stride 0x12C */
    int32_t *time_limit;      /* 0xA03904 */
    int32_t *time_zero;       /* 0xA03900 */
    uint8_t *time_flag;       /* 0xA03908 */
    uint8_t *mission_start;   /* 0xA026D4: (value byte == 2) */
    int32_t *bound_values;    /* 0xA031AC, 6 */
    uint8_t *bound_types;     /* 0xA031C4, 6 */
    uint8_t *atmosphere;      /* 0xA031C4-based field block */
    char *map_files[4];       /* 0xA031F8, 0xA03324, 0xA03450, 0xA0357C */
    int32_t *map_z;           /* 0xA036A8, 8 (v1.9 only) */
    int32_t *map_dimensions;  /* 0xA036C8, 2 */
    int32_t *map_offset;      /* 0xA036D0, 2 */
    char *panorama_file;      /* 0xA036D8 */
} ow_mission_load_globals;

typedef struct {
    void (*reset_state)(void);
    void (*load_string)(uint32_t id, char *buf, int32_t size);
    void (*message_box)(const char *text);
} ow_mission_load_ops;

int32_t ow_mission_load(const uint8_t *data, int32_t *squadmates3,
                        int32_t *suit_out, int32_t *weapons5,
                        int32_t *climate_out,
                        const ow_mission_load_globals *g,
                        const ow_mission_load_ops *ops);

/* mission.c: mission_load_entities (0x483258) and
 * unit_orders_parse (0x4829C8). Entities re-reads the header and
 * environment (climate to its own global) then the body: text
 * lines, flags/counters (labels dropped, values kept in the
 * globals named in mis_tool), triggers/actions as fixed records,
 * nav points (x32), objects (names + 12-byte positions, with the
 * 0xAF1/0xAF2/0xAFA/0xAFB special cases), units (created through
 * the unit_create op, orders parsed into the unit or the scratch
 * block at 0xA03918), pickups. The trailing objective globals at
 * 0xA0319C.. are set unconditionally at the end. */
typedef struct {
    char *text_lines;         /* 0xA015DC, 5 x 0x81 */
    int32_t *flag_count;      /* 0xA01A38 */
    uint8_t *flag_values;     /* 0xA01A18 */
    int32_t *counter_count;   /* 0xA01ABC */
    int32_t *counter_values;  /* 0xA01A3C */
    int32_t *trigger_count;   /* 0xA026EC */
    uint8_t *triggers;        /* 0xA026F0, 0x14 each */
    int32_t *action_count;    /* 0xA02AD8 */
    uint8_t *actions;         /* 0xA02ADC, 0x18 each */
    uint8_t *kind6_count;     /* 0xA03877 */
    int32_t *nav_count;       /* 0xA02420 */
    uint8_t *nav_points;      /* 0xA01AC0, 0x18 each */
    int32_t *climate;         /* 0x9FF758 */
    uint8_t *unit_count_word; /* 0xA026D2 (word) */
    uint8_t *player_count;    /* 0xA02424 */
    int32_t *player_pos;      /* 0xA02428, 3 per player */
    uint16_t *player_angles;  /* 0xA02590, 4 per player */
    uint8_t *side_lists[3];   /* 0xA02680, 0xA0268A, 0xA02694 */
    uint8_t *side_counts[3];  /* 0xA0269E, 0xA0269F, 0xA026A0 */
    uint8_t *objective;       /* 0xA0319C-based tail block */
    uint8_t *side_flags;      /* 0xA026DC */
    int32_t *object_pos;      /* 0xA01864, 3 per object */
    const uint8_t *net_bytes; /* 0xA04629: size byte at +3,
                                 net dword at +3 as well (0xA0462C) */
    uint8_t *scratch_orders;  /* 0xA03918 */
    uint8_t *side_byte_a03804;/* 0xA03804 */
    int32_t *player_start_pos;  /* 0xA03808, object type 0xAF1 */
    uint8_t *player_start_flag; /* 0xA03875 */
} ow_entities_globals;

typedef struct {
    void (*reset_state)(void);
    void (*load_string)(uint32_t id, char *buf, int32_t size);
    void (*message_box)(const char *text);
    int32_t (*net_active)(void);
    int32_t (*net_mode)(void);
    uint8_t *(*unit_get)(int32_t index);
    /* unit_create (0x412CC0) in register terms, like envcb */
    int32_t (*unit_create)(ow_cb_args *args);
    void (*unit_side_op)(uint32_t va, int32_t unit_index);
    void (*object_special)(uint32_t va, int32_t eax, const void *edx_ptr,
                           const void *ebx_ptr);
    /* pickup_create (0x46DDA8): EAX item, EDX pos (already <<5),
     * EBX visible range, ECX collision range (both file units) */
    void (*pickup_create)(int32_t item, const int32_t *pos_scaled,
                          int32_t visible_range, int32_t collision_range);
    void (*per_unit_finalize)(void); /* 0x482940 */
} ow_entities_ops;

int32_t ow_unit_orders_parse(int32_t unit_index, const uint8_t *data,
                             uint8_t *unit, uint8_t *scratch_orders);
int32_t ow_mission_load_entities(const uint8_t *data,
                                 const ow_mission_load_globals *hg,
                                 const ow_entities_globals *g,
                                 const ow_entities_ops *ops);

/* mission.c: mission_start (0x48B728). A pure orchestrator: reset
 * calls, the mission file read/parse/free chain, fog setup from
 * the atmosphere fields of the world struct at 0x9FF620 (floats
 * at +0x3BB0.., clamped to 1.0 by signed bit compare), the detail
 * level switch, display init + mode set, settings/unit/ramp
 * loads, an oasis04/oasis05/oasis07 name remap, and the sound and
 * network setup calls. Subsystem calls that only forward register
 * state go through call0/call_regs by VA. */
typedef struct {
    uint8_t *world;           /* 0x9FF620: env name at +0, atmosphere
                                 fields from +0x3BA4, +0x30B4 byte */
    uint8_t *world_struct;    /* 0x64B5FC, stored into g_world */
    uint8_t **g_world;        /* 0x656B48 */
    const void *startup_ptr;  /* 0x44425C, handed to 0x4CCAF8 */
    int32_t display;          /* 0x1353B38 as a value (EAX) */
    int32_t *sound_state;     /* 0xA045A4: value loaded per call */
    int32_t *net_state;       /* 0x71EAA8: value loaded per call */
    int32_t net_struct;       /* 0x71BED4 as a value (EAX) */
    uint8_t *byte_f8c2d0;     /* 0xF8C2D0 */
    char *rpc_path;           /* 0xA04120 buffer */
    char *gpc_path;           /* 0xA040A0 buffer */
} ow_mission_start_globals;

typedef struct {
    void (*call0)(uint32_t va);
    int32_t (*call_regs)(uint32_t va, ow_cb_args *args);
    int32_t (*net_game_active)(void);
    void (*mission_alloc_buffer)(void);              /* 0x48288C */
    void (*mission_read_file)(const char *path, int32_t net);
    void (*mission_load_entities)(void);             /* 0x483258 */
    void (*mission_free_buffer)(void);               /* 0x48289C */
    void (*fog_set_enabled)(int32_t on);             /* 0x4E7DB4 */
    void (*fog_set_colour)(int32_t r, int32_t g, int32_t b);
    void (*fog_set_range)(float range);              /* 0x4E7EA8 */
    void (*fog_set_factors)(float x, float y, float z);
    void (*load_assets)(const uint8_t *world);       /* 0x48CFB0 */
    void (*units_load)(void);                        /* 0x48C6A8 */
    void (*world_load_ramps)(const void *world_struct,
                             const char *gpc_path,
                             const char *rpc_path);   /* 0x4EC994 */
    int32_t (*mission_run)(void);              /* 0x47916C */
} ow_mission_start_ops;

void ow_mission_start(uint8_t *setup,
                      const ow_mission_start_globals *g,
                      const ow_mission_start_ops *ops);

/* mission.c: the trigger/action engine -- trigger_match
 * (0x485B98), trigger_fire (0x485B20), action_run (0x484F30).
 * Records are the stored forms from the loader: trigger 0x14
 * bytes {u8 kind, pad, i32 a, b, c, d}, action 0x18 bytes
 * {i32 trigger, u8 kind, pad, i32 p0..p3}. trigger_match takes
 * an event packet of the same layout as a trigger record and
 * returns 0, 1, or 2 (2 = the ranged event tests' strict-less
 * case; callers treat any nonzero as a match). The state block
 * is the 0xA03800-based mission-state area (switch table at
 * +0x7C, effect and end-mission fields, string buffers). */
typedef struct {
    uint8_t *state;           /* 0xA03800 */
    uint8_t *flag_values;     /* 0xA01A18 */
    int32_t *counter_values;  /* 0xA01A3C */
    int32_t *trigger_count;   /* 0xA026EC */
    uint8_t *triggers;        /* 0xA026F0 */
    int32_t *action_count;    /* 0xA02AD8 */
    uint8_t *actions;         /* 0xA02ADC */
    char *text_lines;         /* 0xA015DC */
    int32_t *format_values;   /* 0xA0197C */
    int32_t *sound_state;     /* 0xA045A4 */
    uint8_t *player_records;  /* 0x72365C, 0x48E4 each */
    int32_t *snd_id;          /* 0xFA265C */
    int32_t *snd_id2;         /* 0xFA2660 */
    void **snd_pos_slot;      /* 0xFA2684 */
    uint8_t *snd_pos;         /* 0xFA2730 */
    const uint8_t *snd_pos_a; /* 0x5299E4 */
    const uint8_t *snd_pos_b; /* 0x5299F0 */
    uint8_t *snd_flag_ca;     /* 0xF8C1CA */
    uint8_t *snd_flag_cb;     /* 0xF8C1CB */
    const char *end_wavs[8];  /* 0x522597, 0x5225B3, 0x5225CD,
                                 0x5225E9, 0x522604, 0x522620,
                                 0x52263A, 0x522656 */
    /* batch 30 (triggers_update) additions */
    uint8_t *objective;       /* 0xA0319C: last-now +0, accum +4,
                                 running byte +8, seconds +0xC */
    int32_t *current_player;  /* 0x527C44 */
    const int32_t *points_a;  /* 0x5299FC: 5x2 grid of xyz points */
    const int32_t *points_b;  /* 0x529A74: 5 pairs */
    const int32_t *heights;   /* 0x529A9C: 6 heights */
    int32_t *snd_pos_xy;      /* 0xF8C2B8 (two dwords) */
    /* batch 31 (orders/unit helpers) additions */
    uint8_t *live_units;      /* 0x530014, 0xE8 each: mis index
                                 byte +0x20, squad byte +0x39 and
                                 word +0x3C, orders +0xA8 */
    int32_t *live_unit_count; /* 0x530010 */
    uint8_t **live_table;     /* 0x71B878 */
    int32_t *live_table_count;/* 0x71BC60 */
    uint8_t *join_flag;       /* 0xA04650 */
    uint8_t *slot_owners;     /* 0x533AD4: 0x30 bytes */
    uint8_t *item_bufs[8];    /* 0x74807C, 0x7480FC, 0x74817C,
                                 0x7481FC, 0x74827C, 0x7482FC,
                                 0x74837C, 0x74847C */
} ow_action_globals;

typedef struct {
    void (*call0)(uint32_t va);
    int32_t (*call_regs)(uint32_t va, ow_cb_args *args);
    int32_t (*net_game_active)(void);   /* 0x455578 */
    int32_t (*net_mode)(void);          /* 0x4556F8 */
    int32_t (*net_local_player)(void);  /* 0x455610 */
    void (*load_string)(uint32_t id, char *buf, int32_t size);
    void (*hud_broadcast_text)(const char *text, int32_t edx);
} ow_action_ops;

/* mission.c: triggers_update (0x4843FC), the per-frame mission
 * update: objective/clock bookkeeping (0xA0319C block), the
 * timed environmental effects armed by action effects (nuke
 * 0xA03910 with its 0xA03914 handle, bombs 0xA039AC, lightning
 * 0xA039B0 and force fields 0xA039B4 over the shared 4-slot
 * arrays at state +0x3C0/+0x3D0/+0x4E0, comets 0xA0390C), the
 * mission countdown (time globals in the state block), and the
 * time-trigger broadcasts (countdown expiry packet {5,0,0,1,0}
 * and per-second packet {5, minutes, seconds, 0, 0}). */
typedef struct {
    void (*call0)(uint32_t va);
    int32_t (*call_regs)(uint32_t va, ow_cb_args *args);
    int32_t (*time_now)(void);     /* 0x4CC318 */
    int32_t (*frame_dt)(void);     /* 0x4CC53C: word, sign-extended */
    int32_t (*rand15)(void);       /* 0x4C65D9: CRT rand */
    void (*player_vcall8)(const uint8_t *player, int32_t kind);
} ow_trigupd_ops;

void ow_triggers_update(const ow_action_globals *g,
                        const ow_action_ops *aops,
                        const ow_trigupd_ops *ops);

/* mission.c: unit order/flag helpers over the live unit array.
 * unit_get (0x4117F0) is base + index*0xE8. The 0x453450 live
 * table lookup (bounds-checked against 0x71BC60) folds into
 * ow_live_unit_at. orders_on_trigger (0x41427C) scans each
 * unit's orders from the last for the fired trigger and starts
 * the first match (zeroing +0x98/+0xA0, current-order byte
 * +0xA7, squad wake bytes +0x46/+0x169 through the table). */
uint8_t *ow_unit_get(int32_t index, const ow_action_globals *g);
uint8_t *ow_live_unit_at(int32_t index, const ow_action_globals *g);

/* mission.c: player_record (0x47271C) - records +
 * index * 0x48E4 with the game's 32-bit imul/add
 * wrap; and set_startup_callback (0x4CCAF8) -
 * stores the EAX callback into the slot (game
 * 0xFA1CF8) and returns it unchanged. */
uint8_t *ow_player_record(int32_t index, uint8_t *records);
void *ow_set_startup_callback(void *cb, void **slot);

/* angles.c: frame_dt_ms (0x4CC53C - the word at
 * 0x52CEC0 in 70 Hz ticks, sign-extended like every consumer) and
 * frame_scale_get (0x4CC544 - the dword at
 * 0x52CEC4). */
int32_t ow_frame_dt_ms(const int16_t *dt);
int32_t ow_frame_scale_get(const int32_t *scale);

/* world.c: world_get (0x4843D4) - returns the
 * world pointer (game constant 0x9FF620). */
uint8_t *ow_world_get(uint8_t *world);

/* world.c: world_clear_ramps (0x4EC950) - zeroes
 * the ramp/group counts at +0xB540/+0xB544/+0xB548. */
void ow_world_clear_ramps(uint8_t *world);

/* mission.c: lightning_bolt_spawn (0x43852C) - EAX
 * slot data, EDX start vec3, EBX bolt record, ECX
 * length word, one stack kind byte (ret 4). Clears
 * the byte at the bolt record first, clamps a kind
 * above 2 to 0, refuses when the signed threshold
 * byte (stride-8 table at 0x657428) is below 1, else
 * fills the bolt: kind/length stamps, the end vec3
 * from EDX at +0xE0, then 17 copies of the slot vec3
 * from +4 through +0xCC, and back-links the bolt at
 * slot+0x24. */
typedef struct {
    const uint8_t *bolt_table; /* 0x657428 */
} ow_lightning_globals;

void ow_lightning_bolt_spawn(uint8_t *slot_data,
                             const int32_t *start,
                             uint8_t *bolt, int32_t len_word,
                             int32_t kind_arg,
                             const ow_lightning_globals *g);

/* mission.c: sound_play_named (0x4B631C) and
 * voice_play (0x487A10) over the sound helpers by
 * VA (0x4D2EE4 exists-check (AL), 0x4D2F20 load,
 * 0x4D32E0 play - none mapped yet). play_named
 * loads the slot if missing, and when the ECX flag
 * byte is set also ensures the headset-message
 * fallback (slot 0x3039) is loaded before playing
 * the requested slot; slot 0x29E sets the byte at
 * 0xF8C1C8. The sound object pointer is reloaded
 * from [0x135638C] per helper call, as in the game.
 * voice_play picks a name from the Judd (0x529B68),
 * Jet (0x529AB4) or taunt (0x529B54) pointer tables
 * by id (clamped at 0; selector -1 asks
 * local_player (0x435AF0) and reads byte +0x46 of
 * that player record), formats "voices\%s" (five
 * distinct format strings, one per branch) and
 * plays slot id+0x258 with the state at [0xA045A4]
 * through sound_play_named. */
typedef struct {
    int32_t (*call_regs)(uint32_t va, ow_cb_args *args);
} ow_sound_ops;

typedef struct {
    const uint32_t *snd_obj;  /* 0x135638C */
    uint8_t *flag_f8c1c8;     /* 0xF8C1C8 */
    const char *fallback_wav; /* 0x523EB2 */
} ow_sound_globals;

/* mission.c: net_leader_4367cc (0x4367CC, newly
 * mapped) - EAX player: 0 when the player is
 * inactive (0x455704) or another active player's
 * 0x436BEC score beats theirs, 2 on a tie for the
 * lead, else 1. hud_broadcast_text (0x471C2C) -
 * EAX text pointer forwarded in EDX to 0x4740E4 for every one
 * of the 8 player records (records base param)
 * whose byte at +0x10 is set; returns through the
 * previous function's epilogue in the game. */
int32_t ow_net_leader_4367cc(int32_t player,
                             const ow_sound_ops *ops);


void ow_hud_broadcast_text(int32_t param, uint8_t *records,
                           const ow_sound_ops *ops);

int32_t ow_sound_play_named(const char *path, int32_t slot,
                            int32_t flag_ecx,
                            const ow_sound_globals *g,
                            const ow_sound_ops *ops);

/* spt.c: listbox_add_item (0x44AB94, newly mapped)
 * - EAX record, EDX text; returns the insert index
 * or -1 when no item slot (of 150) is free. Clears
 * the current item's +0x204, runs 0x4491E8 /
 * 0x4493E0 when the count at +0xE0 is exactly 0x96
 * and positive, finds the first item whose
 * +0x204-style flag dword (item+0x204 via
 * +0x108+i*0x220+0x204) reads -1, links it into the
 * pointer table at +0x13FC8, assigns the text
 * through the string indirect, marks the previous
 * tail 3, and finishes through 0x4493E0 and
 * 0x44B70C. The compares before the +0x204 stores
 * are dead in the game (stores are unconditional) -
 * transcribed. */
int32_t ow_listbox_add_item(uint8_t *record, const char *text,
                            const ow_textbox_text_ops *tops,
                            const ow_sound_ops *ops);

void ow_listview_colour(uint8_t *record, int32_t index,
                        int32_t v0, int32_t v1, int32_t v2);
void ow_spt_quad_at(uint8_t *record, size_t base_off,
                    int32_t v0, int32_t v1, int32_t v2,
                    int32_t v3);
void ow_spt_set_gated_at(uint8_t *record, size_t off,
                         int32_t value);
void ow_spt_store_at(uint8_t *record, size_t off,
                     int32_t value);

/* spt.c: ow_spt_pair_at stores EDX at base and EBX
 * at base+4 (0x48AD2C/0x48AF6C/0x48B0E8 shapes);
 * ow_spt_set_gated012_at is the 0x48B1F4 store
 * gated on values 0, 1 and 2; ow_scrollbar_colour
 * packs into the scrollbar colour fields by helper
 * index (0x48ADD8+index*0x24; fields in index order
 * 180,184,188,18C,178,17C,190,194,198,19C,1A0). */
void ow_spt_pair_at(uint8_t *record, size_t base_off,
                    int32_t v0, int32_t v1);
void ow_spt_set_gated012_at(uint8_t *record, size_t off,
                            int32_t value);
void ow_scrollbar_colour(uint8_t *record, int32_t index,
                         int32_t v0, int32_t v1, int32_t v2);

/* spt.c: ow_scrollbar_rects_48b19c (0x48B19C,
 * newly mapped): copies +0x23C/+0x240 into
 * +0xDC/+0xE0 and their +0x244/+0x248 sums into
 * +0xE4/+0xE8. */
void ow_scrollbar_rects_48b19c(uint8_t *record);

/* spt.c: listbox_refresh (0x44A880) and
 * listview_finish (0x44E090) - one shape, offset
 * twins. Both run the display font sequence
 * (0x4EFA68 GetDC, 0x48D85C font lookup, SelectObject,
 * GetTextMetricsA, GetTextFaceA, restore and 0x4EFA7C
 * ReleaseDC). Seed the quad when the latch is clear,
 * derive the rows from tmHeight, copy the outer rect
 * and set up the child scrollbar if +0x22C is zero.
 * The listbox also stamps +0xB8=1. */
typedef struct {
    int32_t (*font_begin)(void);
    void *(*font_select)(int32_t index);
    int32_t (*font_release)(int32_t dc, int32_t object);
    int32_t (*font_height)(int32_t dc);
    void (*font_fill)(int32_t dc, int32_t size, uint8_t *buf);
    void (*font_end)(int32_t dc);
    int32_t (*call_regs)(uint32_t va, ow_cb_args *args);
} ow_font_ops;

void ow_listbox_refresh(uint8_t *record,
                        const ow_font_ops *ops);
void ow_listview_finish(uint8_t *record,
                        const ow_font_ops *ops);

/* spt.c: listbox_load_file (0x44B9FC, newly
 * mapped) - EAX record, EDX path; returns 1, or 0
 * when file_size fails (before any font teardown:
 * the early return skips font_end too). Runs
 * listbox_refresh, the font session, sizes and
 * reads the whole file (malloc/free with the +2
 * slack the tail relies on), then word-wraps it
 * into listbox_add_item lines with the display
 * measure fn, the [0x1410398]/[0x141039C] char-step
 * helpers (next/prev) and the exact tab/CR/space
 * handling, hard break included. */
typedef struct {
    int32_t (*measure)(int32_t font_field, const char *seg,
                       int32_t wrap_flag, int32_t *wh);
    int32_t (*file_size)(const char *path);
    void *(*alloc)(int32_t size);
    int32_t (*file_read)(void *buf, const char *path);
    void (*free_mem)(void *p);
    const char *(*str_next)(const char *p);
    const char *(*str_prev)(const char *start,
                            const char *cur);
} ow_lbfile_ops;

int32_t ow_listbox_load_file(uint8_t *record, const char *path,
                             const ow_font_ops *font,
                             const ow_lbfile_ops *ops,
                             const ow_textbox_text_ops *tops,
                             const ow_sound_ops *sops);

typedef struct {
    const uint8_t *names_a;      /* 0x529B68 ptr table */
    const uint8_t *names_b;      /* 0x529AB4 ptr table */
    const uint8_t *names_hi;     /* 0x529B54 ptr table */
    const char *fmt_local_b;     /* 0x5226CC */
    const char *fmt_local_a;     /* 0x5226D6 */
    const char *fmt_sel0;        /* 0x5226E0 */
    const char *fmt_sel_other;   /* 0x5226EA */
    const char *fmt_hi;          /* 0x5226F4 */
    uint8_t *player_records;     /* 0x72365C */
} ow_voice_globals;

typedef struct {
    int32_t (*local_player)(void); /* 0x435AF0 */
} ow_voice_ops;

void ow_voice_play(int32_t voice_id, int32_t selector,
                   const ow_voice_globals *g,
                   const ow_voice_ops *ops,
                   const ow_sound_globals *sg,
                   const ow_sound_ops *sops);

/* mission.c: string_load (0x4D9BB4) - __cdecl
 * (handle_slot, id, buf, bufsize, inserts...).
 * Returns 0 without touching buf when *handle_slot
 * is 0 or LoadStringA fails; otherwise loads the
 * string resource (0x400 cap) and runs it through
 * FormatMessageA (FROM_STRING) into buf, returning
 * its result. The game passes FormatMessage the
 * address of a local dword holding the address of
 * the caller's first insert argument - replicated
 * verbatim (insert_args is that first-insert
 * address from the adapter's varargs frame). */
typedef struct {
    int32_t (*load_string)(void *handle, int32_t id, char *buf,
                           int32_t buf_len);
    int32_t (*format_message)(const char *format, char *buf,
                              int32_t buf_len,
                              const void *args);
} ow_string_load_ops;

int32_t ow_string_load(void *handle, int32_t id, char *buf,
                       int32_t bufsize, const void *insert_args,
                       const ow_string_load_ops *ops);

/* mission.c: string_load_args (0x4D9C3C, newly
 * mapped) - the non-variadic sibling: __cdecl
 * (handle_slot, id, buf, bufsize, args) where args
 * is the caller's FormatMessage arguments pointer,
 * passed straight through. Used by
 * ui_message_box_res for its body text with the
 * title as the single insert. */
int32_t ow_string_load_args(void *handle, int32_t id, char *buf,
                            int32_t bufsize, const void *args,
                            const ow_string_load_ops *ops);

/* mission.c: ui_message_box_res (0x5023B0) -
 * __cdecl varargs (which, inserts...). which packs
 * the entry index in its low signed byte into the
 * 3-dword table at 0x52D57C ({buttons, title id,
 * body id}); title loads through string_load
 * (0x64 cap, caller inserts forwarded), body
 * through string_load_args (0x320 cap) with the
 * title as its single insert. Then the dialog
 * sequence 0x4D94F8 (save mode), 0x4D94B0 twice (EAX 0
 * and the saved mode), 0x4D99A0 (hwnd), and the
 * class-brush save/restore SetClassLongA(hwnd,
 * -10, GetStockObject(4)); the 18 NOPs in the GOG
 * build where retail computed the dialog answer
 * are silent here too - the function returns the
 * first SetClassLongA result (previous class
 * brush), exactly as shipped. */
typedef struct {
    int32_t (*get_display_state)(int32_t eax_val);
    int32_t (*set_display_state)(int32_t eax_val);
    int32_t (*dialog_hwnd)(void);
    int32_t (*get_stock_object)(int32_t what);
    int32_t (*set_class_long)(int32_t hwnd, int32_t index,
                              int32_t value);
} ow_ui_msg_ops;

typedef struct {
    const uint32_t *table;       /* 0x52D57C */
    const int32_t *handle_slot;  /* 0x12B20F8 */
} ow_ui_msg_globals;

int32_t ow_ui_message_box_res(int32_t which,
                              const void *insert_args,
                              const ow_ui_msg_globals *g,
                              const ow_ui_msg_ops *ops,
                              const ow_string_load_ops *sops);

/* mission.c: sound_set_fields (0x4B34E4) - EAX
 * state (passed through to the helpers), DX gate,
 * BX value: stores BX at 0xF8C096 and (DX != 0) at
 * 0xF8C098, calls 0x4B0480 then 0x4B2B78 (both EAX
 * state); on the latter's nonzero AL it calls
 * 0x4D288C ([0x135638C], EDX 1), sets the two dwords
 * at 0xF8C1D4/0xF8C1D8 to -1 and clears 0xF8C23A,
 * else it calls 0x4B35FC (EAX state).
 * sound_event_4b679c (0x4B679C) - EAX state: stops
 * everything: 0x4B6C1C for slots 0..49, clears the
 * byte at 0xF8C004, runs the state reset at
 * 0x4B6838, stops (0x4D31D4) every loaded slot, and
 * when the byte at 0xF89DFC is not 0xFF calls
 * 0x4D2200 with the [0xF89DF9] dword >> 0x18 and
 * sets the byte to 0xFF. */
typedef struct {
    uint16_t *field_c096;   /* 0xF8C096 */
    uint8_t *flag_c098;     /* 0xF8C098 */
    const uint32_t *snd_obj;/* 0x135638C */
    int32_t *field_c1d4;    /* 0xF8C1D4 */
    int32_t *field_c1d8;    /* 0xF8C1D8 */
    uint8_t *flag_c23a;     /* 0xF8C23A */
} ow_sound_set_fields_globals;

void ow_sound_set_fields(int32_t state, int32_t edx_val,
                         int32_t ebx_val,
                         const ow_sound_set_fields_globals *g,
                         const ow_sound_ops *ops);

typedef struct {
    const uint32_t *snd_obj; /* 0x135638C */
    uint8_t *flag_c004;      /* 0xF8C004 */
    const int32_t *field_9df9; /* 0xF89DF9 */
    uint8_t *flag_9dfc;      /* 0xF89DFC */
} ow_sound_stop_globals;

void ow_sound_event_4b679c(int32_t state,
                           const ow_sound_stop_globals *g,
                           const ow_sound_ops *ops);

/* mission.c: sound_event_4b3544 (0x4B3544) - EAX
 * state. Calls 0x4B343C(state), 0x4D288C(snd obj,1),
 * clears 0xF8C23A, sets the 0xF8C1D4/0xF8C1D8 pair to
 * -1; unless the mode word ([0xF8C094] >> 0x10) is
 * 0x1A it stops slots 0..49 via 0x4B6C1C; stamps
 * 0xFFFF over both words of the F8C094 dword,
 * clears 0xF8C098 / 0xF89C44 / 0xF8C004, runs the
 * 0x4B6838 reset, stops every loaded slot, and
 * finishes with the no-arg call at 0x4F9630 (EAX =
 * the last exists result, as in the game). */
typedef struct {
    const uint32_t *snd_obj; /* 0x135638C */
    uint8_t *flag_c23a;      /* 0xF8C23A */
    int32_t *field_c1d4;     /* 0xF8C1D4 */
    int32_t *field_c1d8;     /* 0xF8C1D8 */
    int32_t *field_c094;     /* 0xF8C094 */
    uint8_t *flag_c098;      /* 0xF8C098 */
    int32_t *field_9c44;     /* 0xF89C44 */
    uint8_t *flag_c004;      /* 0xF8C004 */
} ow_sound_event3544_globals;

void ow_sound_event_4b3544(int32_t state,
                           const ow_sound_event3544_globals *g,
                           const ow_sound_ops *ops);

/* mission.c: sound_load_named (0x4B63B4) - EDX
 * mission/level name. Maps the name through the
 * stricmp dispatch over the string cluster at
 * 0x523ECF (str_base; offsets in the core are
 * VA-0x523ECF) to a GRY file and a music byte at
 * 0xF89DFC, with the [0x52BC18]/[0x52BC14] level
 * fields and flag bytes some names carry; the
 * local 16-byte buffer starts as the sentinel
 * template at str_base+0 and the tail loads it
 * through 0x4D1EC8 (EAX=EDX=buf) unless the buffer
 * still equals the sentinel at str_base+0x152 (the
 * dead01/dead1m and mik01 arms, and unmatched
 * names, which also stamp 0xFF). */
typedef struct {
    const char *str_base;    /* 0x523ECF */
    int32_t *field_52bc18;   /* 0x52BC18 */
    int32_t *field_52bc14;   /* 0x52BC14 */
    uint8_t *flag_9dfc;      /* 0xF89DFC */
    uint8_t *flag_9c84;      /* 0xF89C84 */
    uint8_t *flag_9c73;      /* 0xF89C73 */
    uint8_t *flag_9c86;      /* 0xF89C86 */
} ow_sound_load_globals;

void ow_sound_load_named(const char *name,
                         const ow_sound_load_globals *g,
                         const ow_sound_ops *ops);

/* 0x4CCB20..0x4CCBF6. Forty rows of 60 bytes hold the original
 * 32-bit pointers, ten child slots and eleven separate flags.
 * Three results use the Watcom EDX:EAX register pair. */
int32_t ow_selector_reset(uint8_t *rows);
int32_t ow_selector_parent(const uint8_t *rows, int32_t row);
uint64_t ow_selector_bind(uint8_t *rows, int32_t row, int32_t parent);
int32_t ow_selector_attach(uint8_t *rows, int32_t row, int32_t slot,
                           int32_t child);
uint64_t ow_selector_child(const uint8_t *rows, int32_t row, int32_t slot);
uint64_t ow_selector_set(const uint8_t *rows, int32_t row, int32_t slot,
                         int32_t value);

/* 0x4169B8 returns EDX:EAX. Track state at [object+188]+174
 * has ten 28-byte frames. The sound path uses the game's 52-byte
 * request and its separate three-dword position buffer. */
uint64_t ow_track_step(uint8_t *frame, int32_t delta, uint8_t *rows);
int32_t ow_track_update(uint8_t *state, uint8_t *rows);
int32_t ow_dispatch_object_track(uint8_t *obj, uint8_t *rows);
int32_t ow_dispatch_object_frame(uint8_t *obj, uint8_t *rows,
                                uint8_t *request, uint8_t *pos,
                                const ow_sound_ops *ops);
int32_t ow_object_frame_flag(uint8_t *obj, int32_t value);

/* Mission setup and frame state, including partial-register returns. */
int32_t ow_input_pause_key(int32_t eax, const uint8_t *key);
int32_t ow_player_setup_flag(int32_t eax, uint8_t *flag, int enabled);
int32_t ow_player_body(int32_t index, uint32_t base);
int32_t ow_triggers_resume(uint8_t *paused, int32_t *baseline,
                           const ow_sound_ops *ops);
uint64_t ow_session_exchange(uint8_t *session, int32_t value);
int32_t ow_render_latch_frame(int32_t *previous, int32_t *current,
                              int32_t *ticks, const uint32_t *frame,
                              const int16_t *dt);

/* The dispatchers use separate operations for executable addresses
 * and pointers supplied by the callback slot or a live vtable. */
int32_t ow_dispatch_node(const uint8_t *node, int32_t edx, int32_t ebx,
                         int32_t ecx, uint32_t callback,
                         const ow_sound_ops *indirect);
int32_t ow_dispatch_object(const uint8_t *obj, int32_t index, int32_t edx,
                           int32_t ecx, const ow_sound_ops *ops,
                           const ow_sound_ops *indirect);
int32_t ow_dispatch_player(uint8_t *player, const ow_sound_ops *ops);
int32_t ow_dispatch_actor(uint8_t *obj, const ow_sound_ops *ops);
int32_t ow_view_offset(int32_t index, uint32_t base);
int32_t ow_view_basis(int32_t index, uint32_t base);
int32_t ow_view_transform(int32_t index, const uint8_t *node,
                          const ow_sound_ops *ops);

/* mission.c: startup_callback (0x44425C, the
 * callback stored by set_startup_callback) - EAX
 * code: code-1 below 0x1F4 (signed) calls 0x452100
 * with the code, code-1 below 0x3E8 calls 0x474640
 * with code-0x1F5, above does nothing.
 * input_state (0x4CDC84) - EAX binding, EDX source
 * selector, byte result in AL (upper EAX is the
 * last helper's residue, as in the game). Source 0
 * recomputes: binding 7 ORs 0x4F3BB0/0x4E6354/
 * 0x4F37F0 (EAX chained), other bindings OR
 * 0x4F380C/0x4F3C7C/0x4E6960 on the zero-extended
 * binding byte and cache it at state[binding*8];
 * sources 1..7 read the cached byte at
 * state[binding*8+source]; anything else is 0. */
int32_t ow_startup_callback(int32_t code, int32_t ebx, int32_t ecx,
                             const ow_sound_ops *ops);
int32_t ow_input_state(int32_t binding, int32_t source,
                       uint8_t *state_table,
                       const ow_sound_ops *ops);

/* 0x4F3870 reads Pause, Print Screen, and F10 via a signed
 * 16-bit GetAsyncKeyState callback. 0x4DCF1C copies one raw
 * bank into block+0x200. 0x4CDC1C replaces AL with [0xFA2B58]. */
int32_t ow_input_keyboard(int32_t eax, uint8_t *pause_key,
                          int16_t (*async_key)(int32_t key),
                          const ow_sound_ops *ops);
int32_t ow_input_merge_keys(int32_t eax, uint8_t *block, int32_t mode,
                            const ow_sound_ops *ops);
int32_t ow_input_keyboard_flag(int32_t eax, uint8_t flag);
int32_t ow_input_set_keyboard_flag(int32_t eax, uint8_t *flag);
int32_t ow_environment_name(char *out, const char *name);
int32_t *ow_font_slot(int32_t eax, int32_t *fonts);
void ow_control_rect(uint8_t *record, int32_t x, int32_t y,
                     int32_t width, int32_t height);

/* 0x4F3CBC polls device 2. The DirectInput methods are adapter callbacks. */
typedef struct {
    int32_t device;              /* object address 0x1355EE0, passed in EAX */
    uint8_t *values;             /* 0x1355EC9, +X -X +Y -Y and three buttons */
    int32_t *timing;             /* 0x1355ED0, start, last, elapsed, waiting */
    const int32_t *delay;        /* 0x52D2E8 */
    int32_t (*tick)(void);       /* timeGetTime via 0x141056C */
} ow_input_pointer_globals;
typedef struct {
    int32_t (*get_state)(uint32_t handle, uint8_t state[16]);
    int32_t (*acquire)(uint32_t handle);
} ow_pointer_ops;

int32_t ow_input_pointer(int32_t edx, const ow_input_pointer_globals *g,
                         const ow_sound_ops *ops);
int32_t ow_pointer_refresh(uint8_t *device, const ow_pointer_ops *ops);
int32_t ow_pointer_axis(const uint8_t *device, unsigned axis);
int32_t ow_pointer_button(const uint8_t *device, unsigned button, int32_t edx);

/* DirectInput joystick (0x502A58) and input stage (0x4E6994). */
typedef struct {
    int32_t (*poll)(void *device);
    int32_t (*get_state)(void *device, int32_t size, void *state);
    int32_t (*acquire)(void *device);
} ow_joystick_ops;

int32_t ow_joystick_refresh(uint8_t *device, const ow_joystick_ops *ops);
int32_t ow_joystick_button(const uint8_t *device, int32_t index);
/* direction is one of the twelve signed half-axes, positive first. */
int32_t ow_joystick_axis(const uint8_t *device, unsigned direction);
int32_t ow_joystick_pov(const uint8_t *device, int32_t index, int32_t angle);
const uint8_t *ow_joystick_caps(const uint8_t *device);
int32_t ow_joystick_button_count(const uint8_t *device);
int32_t ow_input_joystick(uint8_t *out, uint8_t *device,
                          const int32_t *interval, int32_t (*tick)(void),
                          const ow_sound_ops *ops);

/* 0x4D939C. Pointers in state and nodes are 32-bit runtime
 * addresses. The arena contains whole 0x204-byte nodes.
 * Both the timer and the terminal dispatch can change state. */
typedef struct {
    uint8_t *state;           /* 0x12B2094 through 0x12B20B3 */
    const uint8_t *nodes;     /* 0x1291E94 */
    uint32_t base, size;      /* runtime address and arena byte count */
    int32_t (*tick)(void);
    void (*notify)(uint32_t callback, int32_t action);
} ow_input_sequence_globals;

int32_t ow_input_sequence(int32_t eax, const ow_input_sequence_globals *g);

/* Raw bank data for 0x4DCAA0 / 0x4DCBEC. State begins at
 * 0x12B240C. The device slot at 0x12B2194 can change on a read. */
typedef struct {
    int32_t (*state)(void *device, int32_t size, void *keys);
    int32_t (*events)(void *device, uint32_t *events, uint32_t *count);
    int32_t (*acquire)(void *device);
    int32_t (*sequence)(int32_t scan);
} ow_key_ops;

int32_t ow_input_read_keys(uint8_t *state, void *const *slot,
                           const ow_key_ops *ops);
int32_t ow_input_read_events(uint8_t *state, void *const *slot,
                             const uint32_t *limit, const ow_key_ops *ops);

/* Input bindings, including the first-control queries for binding 7. */
int32_t ow_binding_keyboard(int32_t binding, const uint8_t *table,
                            const ow_sound_ops *ops);
int32_t ow_binding_device(int32_t binding, const uint8_t *table,
                          uint8_t *values, const ow_sound_ops *ops);
int32_t ow_input_first_key(const uint8_t *merged);
int32_t ow_input_clear_merged_key(int32_t key, uint8_t *merged);
int32_t ow_binding_first_key(const ow_sound_ops *ops);
int32_t ow_binding_first_pointer(const uint8_t *device, int32_t edx,
                                 const ow_sound_ops *ops);
int32_t ow_binding_first_joystick(const uint8_t *device,
                                  const ow_sound_ops *ops);

/* 0x4D9270 appends a fresh root and its descendants. The block
 * is 0x20220 bytes starting at 0x1291E94, including the pool,
 * allocation count and sequence globals. base is the runtime
 * address of byte 0. 0x41EF00 registers the game table and
 * initializes the flags beginning at 0x647418. */
int32_t ow_input_tree_build(const uint8_t *stream, int32_t length,
                            uint32_t callback, uint8_t *block, uint32_t base);
int32_t ow_input_tree_init(uint8_t *flags, uint32_t stream,
                           uint32_t callback, const ow_sound_ops *ops);

/* The 32-bit MSG on the 0x4D98D4 stack occupies 0x1C bytes. */
typedef struct {
    uint32_t hwnd, message;
    int32_t wparam, lparam;
    uint32_t time;
    int32_t x, y;
} ow_pump_msg;

typedef struct {
    int32_t (*peek)(ow_pump_msg *msg);
    int32_t (*accelerate)(int32_t hwnd, int32_t table, ow_pump_msg *msg);
    void (*translate)(ow_pump_msg *msg);
    void (*dispatch)(ow_pump_msg *msg);
} ow_pump_ops;

int32_t ow_window_handle(const uint8_t *window);
int32_t ow_window_accelerator(const uint8_t *window);
int32_t ow_window_active(const uint8_t *window);
int32_t ow_pump_mode_set(int32_t mode, int32_t *slot);
int32_t ow_movie_close(int32_t *state, void (*send)(const char *command));
int32_t ow_message_pump(const uint8_t *window, const int32_t *mode,
                        int32_t quit_buf, const ow_pump_ops *win,
                        const ow_sound_ops *ops);

/* Action flags at 0x647418, plus the five-dword block at
 * 0x64750C. Both reset helpers take the same base pointer.
 * Setters require a writable index. Only the getter filters IDs.
 * The mode-zero gate at 0x527B34 is a separate dword. */
int32_t ow_action_flags_reset(uint8_t *flags);
int32_t ow_action_flags_reset_extra(uint8_t *flags);
int32_t ow_action_flag_enable(int32_t index, uint8_t *flags);
int32_t ow_action_flag_set(int32_t index, int32_t value, uint8_t *flags);
int32_t ow_action_flag_get(int32_t index, const uint8_t *flags);
int32_t ow_action_gate_set(int32_t value, uint8_t *gate);

/* MCI commands for the movie player. Raw status values pass through
 * as 32-bit EAX, including errors. */
typedef struct {
    int32_t (*cmd)(const char *command, char *reply, uint32_t size, int32_t hwnd);
    void (*format)(char *out, const char *fmt, int32_t value);
    int32_t (*compare)(const char *a, const char *b);
} ow_mci_ops;

typedef struct {
    const uint8_t *window;      /* 0x1356430 */
    const int32_t *volume;      /* 0x52D56C */
    int32_t *playing;           /* 0x13FB010 */
} ow_movie_control;

int32_t ow_movie_volume(int32_t volume, const ow_mci_ops *mci);
int32_t ow_movie_start(int32_t mode, const ow_movie_control *g,
                       const ow_mci_ops *mci, const ow_sound_ops *ops);
int32_t ow_movie_seek(int32_t edge, const ow_movie_control *g,
                      const ow_mci_ops *mci);
int32_t ow_movie_step(int32_t direction, const ow_movie_control *g,
                      const ow_mci_ops *mci);
int32_t ow_movie_stopped(const ow_mci_ops *mci);

/* 0x5009E8 waits while [0x13FB010] is exactly 1. EAX=1 permits
 * a skip. The return is 2 for Escape, 1 for another skip key,
 * or 0 when the wait ends without a key press. */
int32_t ow_movie_wait(int32_t allow_skip, int32_t *playing,
                      const uint8_t *window, int32_t (*wait_message)(void),
                      int16_t (*async_key)(int32_t key),
                      const ow_sound_ops *ops);

/* The four dwords at 0x13FB010 hold playback, alias, scaling
 * and device state. The alias window handle precedes them. */
typedef struct {
    int32_t *state;
    int32_t *child;
    const int32_t *volume;
    const uint8_t *window;
    const ow_ff_search_dirs *search;
} ow_movie_globals;

typedef struct {
    void (*open)(char *out, const char *path, int32_t parent);
    void (*place)(char *out, int32_t x, int32_t y, int32_t w, int32_t h);
    void (*error)(int32_t code, char *text, uint32_t size);
} ow_movie_format;

int32_t ow_input_flush(uint8_t *records, const ow_sound_ops *ops);
int32_t ow_movie_scaling(int32_t scale, int32_t *state);
int32_t ow_movie_playing(const int32_t *state);
int32_t ow_movie_finished(int32_t eax, int32_t *state);
int32_t ow_movie_place(int32_t x, int32_t y, int32_t w, int32_t h,
                       const int32_t *state, const ow_movie_format *fmt,
                       const ow_mci_ops *mci, const ow_sound_ops *ops);
int32_t ow_movie_open(const char *path, int32_t x, int32_t y, int32_t w,
                      int32_t h, const ow_movie_globals *g,
                      const ow_movie_format *fmt, const ow_mci_ops *mci,
                      const ow_sound_ops *ops);
int32_t ow_movie_play(const char *path, int32_t x, int32_t y, int32_t w,
                      int32_t h, int32_t flags, const ow_movie_globals *g,
                      const ow_mci_ops *mci, const ow_sound_ops *ops);

/* Input poll (0x4CDD80) and its keyboard helpers (0x4DD090,
 * 0x4DD108). The game passes the scan code in EAX. The poll
 * preserves the final EAX and toggles the dword at 0xFA2B54
 * when the merged byte for scan 0x29 is nonzero. */
int32_t ow_input_poll(int32_t *toggle, const ow_sound_ops *ops);
int32_t ow_input_key_read(int32_t key, const uint8_t *merged);
int32_t ow_input_key_clear(int32_t key, int32_t *mode,
                           uint8_t *raw0, uint8_t *raw1);
int32_t ow_input_device_status(int32_t source, const uint8_t flags[3]);
int32_t ow_input_key_set(int32_t key, uint8_t *merged);
int32_t ow_input_reset_events(int32_t eax, uint8_t *block);
int32_t ow_input_reset_merged(uint8_t *block);
int32_t ow_input_reset_banks(int32_t eax, uint8_t *block, int32_t mode,
                             const ow_sound_ops *ops);

/* render.c: dd_enum_modes_callback (0x4F0304) -
 * the __stdcall DirectDraw EnumDisplayModes
 * callback: keeps 16bpp modes (desc+0x54) with
 * width (desc+0xC) <= 0x280 unsigned while the
 * count at ctx[0] is below 0x1E, storing
 * {width, height (desc+8), bpp} at ctx+4+count*12;
 * always returns 1. */
int32_t ow_dd_enum_modes_callback(const uint8_t *desc,
                                  uint32_t *ctx);

/* mission.c: sound_play (0x4AE6B4) - AL flag byte
 * in, everything else from globals. A failed device
 * check (0x4D03CC) exits directly. A ready device
 * with id -1 resets the request, then exits.
 * Stamps the table word pair and
 * dword (24-byte entries at 0x52BE80) into
 * 0xFA2680/82/6C, applies the per-id field overrides
 * (0x77 level shapes by [0x52BC18]==5, the
 * 0x22/28/2B gate on 0xF8C23B and mode 0x19, the
 * 0x52 fallback, else entry dwords +8/+0xC/+0x10),
 * the flag bytes for ids 0x88/0x38, the 0x99 volume
 * curve over [0xF89C50] (94*x/127 ramps, reset at
 * 0xFF, clamped 0..0x63 through a movsx AL), the
 * id-0x49 string gate (0x4828A8 fill + strcmp
 * against 0x523B1A + the [0xF8C2CC] <= -0x514
 * skip), then 0x4CCCD8/0x4CCDE0 by the flag and
 * 0x4CD1D4. */
typedef struct {
    const uint32_t *snd_obj;    /* 0x135638C */
    const int32_t *snd_id;      /* 0xFA265C */
    const int32_t *field_2660;  /* 0xFA2660 */
    const uint8_t *table;       /* 0x52BE80, 24-byte entries */
    uint16_t *out_w0;           /* 0xFA2680 */
    uint16_t *out_w1;           /* 0xFA2682 */
    int32_t *out_266c;          /* 0xFA266C */
    int32_t *out_2674;          /* 0xFA2674 */
    int32_t *out_2678;          /* 0xFA2678 */
    int32_t *out_267c;          /* 0xFA267C */
    int32_t *out_2668;          /* 0xFA2668 */
    uint8_t *flag_c23b;         /* 0xF8C23B */
    uint8_t *flag_9c69;         /* 0xF89C69 */
    uint8_t *flag_c018;         /* 0xF8C018 */
    const int32_t *field_52bc18;/* 0x52BC18 */
    const int32_t *field_c092;  /* 0xF8C092 */
    int32_t *field_9c50;        /* 0xF89C50 */
    const int32_t *field_c2cc;  /* 0xF8C2CC */
    const char *str_523b1a;     /* 0x523B1A */
} ow_sound_play_globals;

void ow_sound_play(int32_t flag_al,
                   const ow_sound_play_globals *g,
                   const ow_sound_ops *ops);

/* mission.c: sound_event (0x4AEC04) - EAX ignored,
 * EDX mode. Always stores the mode first; modes
 * 1/3/4/6/7 stamp flag bytes, modes 2 and 5 set
 * snd_id (0x92, resp. 0x54 then 0x4E) and call
 * sound_play (0x4AE6B4, EAX 0) through ops. */
typedef struct {
    int32_t *mode_store;    /* 0xF8C1C4 */
    int32_t *snd_id;        /* 0xFA265C */
    uint8_t *flag_9c6f;     /* 0xF89C6F mode 1 */
    uint8_t *flag_9c71;     /* 0xF89C71 mode 2 */
    uint8_t *flag_c108;     /* 0xF8C108 mode 3 (0x7F) */
    uint8_t *flag_c238;     /* 0xF8C238 mode 3 */
    uint8_t *flag_9c70;     /* 0xF89C70 mode 3 */
    uint8_t *flag_c1c8;     /* 0xF8C1C8 mode 4 */
    int32_t *field_9c50;    /* 0xF89C50 mode 6 (zeroed) */
    uint8_t *flag_c1c9;     /* 0xF8C1C9 mode 6 */
    uint8_t *flag_9c87;     /* 0xF89C87 mode 7 */
} ow_sound_event_globals;

/* The request at 0xFA265C ends just before the twenty pairs at
 * 0xFA2690. The mixer receives the entire request by value. */
typedef struct {
    uint32_t word[13];
} ow_sound_packet;

typedef struct {
    uint8_t *request;
    int32_t (*slots)[2];
    const int32_t *device;
    const ow_sound_ops *ops;
    int32_t (*send_packet)(uint32_t addr, int32_t device,
                           const uint8_t *request);
} ow_sound_queue;

int32_t ow_sound_queue_init(const ow_sound_queue *q);
int32_t ow_sound_first_empty(const ow_sound_queue *q);
int32_t ow_sound_count_id(const ow_sound_queue *q, int32_t id);
int32_t ow_sound_update(const ow_sound_queue *q);
int32_t ow_sound_submit(const ow_sound_queue *q, int32_t incoming);
int32_t ow_sound_stop_request(const ow_sound_queue *q, int32_t incoming);
int32_t ow_sound_clear_slot(const ow_sound_queue *q, int32_t index);
int32_t ow_sound_sweep(const ow_sound_queue *q);
int32_t ow_sound_flush_slots(const ow_sound_queue *q, int32_t channel);

typedef struct {
    const uint8_t *disabled;
    const int32_t *session;
    int32_t *available;
    uint8_t *active;
    int32_t (*records)[4];
    int32_t (*done)(int32_t session, int32_t channel);
} ow_sound_channels;

int32_t ow_sound_refresh(uint8_t *device, const ow_sound_channels *m);

int32_t ow_sound_request_reset(uint8_t *request);
int32_t ow_sound_channel_state(int32_t eax, int32_t index, uint8_t muted,
                               int32_t session, const uint8_t *channels);
void ow_sound_event(int32_t mode,
                    const ow_sound_event_globals *g,
                    const ow_sound_ops *ops);

/* mission.c: the nearest-position trackers behind
 * force_field_tick (0x4AEE20) and its two unmapped
 * siblings: the one-slot form at 0x4AEDCC (slot
 * 0xF8C240) and the two-slot form at 0x4AECC4 (slots
 * 0xF8C2A0/0xF8C2AC). EDX position; the entry EAX is
 * ignored. An unset slot takes the position; a set
 * slot keeps whichever of slot/position is nearer
 * the target (vec3_distance at 0xF8C2B8), the
 * two-slot form demoting slot A into B. */
typedef struct {
    int32_t *slot;          /* 12 bytes */
    uint8_t *flag;
    const int32_t *target;  /* 0xF8C2B8 */
} ow_nearest1_globals;

void ow_nearest_track1(const int32_t *pos,
                       const ow_nearest1_globals *g);
void ow_force_field_tick(const int32_t *pos,
                         const ow_nearest1_globals *g);

typedef struct {
    int32_t *slot_a;
    int32_t *slot_b;
    uint8_t *flag_a;
    uint8_t *flag_b;
    const int32_t *target;
} ow_nearest2_globals;

void ow_nearest_track2(const int32_t *pos,
                       const ow_nearest2_globals *g);

/* mission.c: player_spawn_finalize (0x482940) -
 * walks [0xA039A8] 16-byte entries at 0xA0391D; for
 * type 2/3 entries appends their data bytes (from
 * entry+2, count byte at entry+1) to the list at
 * 0xA026A2 counted by the byte at 0xA026A1, capped
 * at 0x18 entries. No calls, no register inputs. */
typedef struct {
    const int32_t *count;   /* 0xA039A8 */
    const uint8_t *entries; /* 0xA0391D */
    uint8_t *out_count;     /* 0xA026A1 */
    uint8_t *out;           /* 0xA026A2 */
} ow_spawn_finalize_globals;

void ow_player_spawn_finalize(const ow_spawn_finalize_globals *g);
void ow_orders_on_trigger(int32_t trigger_index,
                          const ow_action_globals *g);
void ow_unit_set_invulnerable(int32_t mis_index, int32_t value,
                              const ow_action_globals *g);
void ow_unit_set_unarmed(int32_t mis_index, int32_t value,
                         const ow_action_globals *g);
void ow_unit_set_wounded(int32_t mis_index,
                         const ow_action_globals *g);
void ow_unit_join_player(int32_t mis_index,
                         const ow_action_globals *g);

/* mission.c: unit_activate (0x4143E0), unit_kill (0x414364),
 * unit_give_item (0x474830), unit_release_link (0x453490) and
 * unit_spawn_pos (0x413E50). Activate wakes the unit (releasing
 * its parent's squad links through the slot-owner bytes when
 * +0x3F is set), resets orders/timers/position and spawns each
 * squad member at a formation offset (0x4335E4 by VA) with the
 * 0x61 teleport sound; kill calls the +0x30 vtable slot on each
 * living squad member; give_item walks the 8 player records. */
typedef struct {
    void (*call0)(uint32_t va);
    int32_t (*call_regs)(uint32_t va, ow_cb_args *args);
    /* [live+0x3C] vtable slot +0x34 with EDX 1, EBX the vtable */
    void (*vcall_activate)(const uint8_t *live);
    /* [live+0x3C] vtable slot +0x30 with EDX member, EBX unit */
    void (*vcall_kill)(const uint8_t *live, int32_t member,
                       const uint8_t *unit);
} ow_unit_ops;

void ow_unit_release_link(int32_t index, const ow_action_globals *g);
void ow_unit_spawn_pos(int32_t parent_index, int32_t member_off,
                       int32_t out[3], const uint8_t *live_units,
                       const ow_create_ops *ops);
void ow_unit_activate(int32_t mis_index, const ow_action_globals *g,
                      const ow_unit_ops *ops);
void ow_unit_kill(int32_t mis_index, const ow_action_globals *g,
                  const ow_unit_ops *ops);
void ow_unit_give_item(int32_t item, const ow_action_globals *g,
                       const ow_unit_ops *ops);

/* mission.c: player_give_item (0x473B9C). Item ids are unsigned
 * 16-bit: 0xA28 health (+max/2 clamped, words +0x20/+0x22),
 * 0xA32 armor (words +0x4604/+0x4606), 0xA46 and 0xA50 timed
 * fields (+0x4620/+0x4624), weapons 0x9C4/0x9CE/0x9D8/0x9E2/
 * 0x9EC/0x9F6 gated on 0x4739F8; everything else refuses (0).
 * Successful grants announce through 0x4740E4 with the buffer
 * for the class and, for the local player ([rec] == 0), play
 * positional sounds at rec+0x298. The buffers are the eight
 * 0x74807C.. data areas. */
int32_t ow_player_give_item(uint8_t *rec, int32_t item,
                            const ow_action_globals *g,
                            const ow_unit_ops *ops);

/* mission.c: units_load (0x48C6A8). Loads the environment
 * model's .tpc/.dpc, then every model file and unit file from
 * the world lists (names at world+0x144/+0xAA4, 0x12C stride),
 * reading .tpc data at the arch_b cursor and .dpc at arch_a
 * (file_read_into return sizes advance both), running tpc_load
 * (append counter from 1), environment/model dpc setup, then
 * opens units.ff on a scratch archive and registers the four
 * world name fields at +0x3BD8.. (MISN\\ prefix) through
 * 0x450E78/0x450DB8 or the 0x450E28 fallback, finishing with
 * textures_fit_memory and the archive close. The flag byte
 * (AL) selects the argument name over the world name and drops
 * the STRUCTS\\ / UNITS\\ path prefixes. */
typedef struct {
    uint8_t *world;           /* 0x9FF620 */
    uint8_t *arch_a;          /* 0xA0472C: .dpc cursor base */
    uint8_t *arch_b;          /* 0xB8472C: .tpc cursor base */
    uint8_t **current_data;   /* 0x12B3970 */
    void *ff_scratch;         /* adapter-owned ff archive */
    const char *empty_str;    /* 0x5233F3 */
    int32_t tail_obj;         /* 0x657714 as a value (EAX) */
} ow_units_load_globals;

typedef struct {
    void (*call0)(uint32_t va);
    int32_t (*call_regs)(uint32_t va, ow_cb_args *args);
    void (*file_probe)(const char *path);              /* 0x4CE674 */
    int32_t (*file_read_into)(void *buf, const char *path);
    int32_t (*tpc_load)(const uint8_t *data, int32_t append);
    int32_t (*call_eax_stack6)(uint32_t va, int32_t eax_val,
                               const int32_t vals[6]);
} ow_units_load_ops;

void ow_units_load(int32_t flag, const char *name_arg,
                   const ow_units_load_globals *g,
                   const ow_units_load_ops *ops);

/* mission.c: pickup_create (0x46DDA8), countdown_display
 * (0x437420) and mission_reset_state (0x482B54). Pickups append
 * 148-byte records at 0x721158 under the word count at
 * 0x7210D0 (max 64): position (already x32), |visible| x32 with
 * the sign as the hidden byte at +0x91, |collision| x32, item,
 * category pointer (0x7210D6 + category*8 by the item ranges:
 * 0x9C4/0x9CE/0x9D8/0x9E2/0xA28/0xA32 map to 0..5, else 6), the
 * sequence byte and a live byte. countdown_display stores
 * minutes/seconds/1 at 0x657164. mission_reset_state clears
 * the player/side counts, the 0xA026BA.. byte run, the effect
 * latches and timers, marks the striker byte 0xFF, releases
 * the nuke handle (0x4E71CC) and zeroes the param dwords of
 * all 50 trigger records. */
typedef struct {
    uint8_t *records;       /* 0x721158 */
    int32_t *count_word;    /* 0x7210D0 (low word counts) */
    const uint8_t *cat_table; /* 0x7210D6 */
} ow_pickup_globals;

void ow_pickup_create(int32_t item, const int32_t *pos_scaled,
                      int32_t visible_range, int32_t collision_range,
                      const ow_pickup_globals *g);
void ow_countdown_display(int32_t minutes, int32_t seconds,
                          int32_t *values /* 0x657164 */);

typedef struct {
    int32_t (*call_regs)(uint32_t va, ow_cb_args *args);
} ow_reset_ops;

void ow_mission_reset_state(const ow_entities_globals *eg,
                            uint8_t *state /* 0xA03800 */,
                            uint8_t *misc_a026 /* 0xA02690 */,
                            const ow_reset_ops *ops);

/* mission.c: blow_tower (0x427B88) and destroy_all_structures
 * (0x427FF8), the action-effect entries. blow_tower seeds the
 * burst state at 0x647904 (0, 0, 0x60) and the word at
 * 0x6482B0, bursts at the tower position 0x648390 (0x431E0C,
 * then a kind 2/3 particle by rand bit), network-sends when
 * in a game, drops the 0x46E4C0 object's +0x394 field to -30
 * and plays sound 0x69. destroy_all calls 0x4260E4 on each of
 * the [0x64791C] records at 0x647920 (stride 0x2C), then sets
 * byte +7 on each of the [0x64839C] pointers at 0x6483A0. */
typedef struct {
    uint8_t *fx;          /* 0x647904 */
    uint16_t *fx_word;    /* 0x6482B0 */
    int32_t tower_pos;    /* 0x648390 as a value (EAX) */
    int32_t *snd_id;      /* 0xFA265C */
    uint8_t *records;     /* 0x647920 */
    int32_t *record_count;/* 0x64791C */
    uint8_t **ptrs;       /* 0x6483A0 */
    int32_t *ptr_count;   /* 0x64839C */
} ow_fx_globals;

typedef struct {
    int32_t (*call_regs)(uint32_t va, ow_cb_args *args);
    int32_t (*rand15)(void);
    int32_t (*net_game_active)(void);
} ow_fx_ops;

/* mission.c: unit_create (0x412CC0, ret 0x14). Fills the next
 * live unit record (0x530014 stride 0xE8) at [0x530010],
 * capped at 64 units. The class byte at +0x38 comes from the
 * 36-entry type table. Player members use one-based formation
 * offsets and 0x412B84. The other members use zero-based
 * offsets and per-type setup. */
typedef struct {
    uint8_t *live_units;      /* 0x530014 */
    int32_t *live_unit_count; /* 0x530010 */
    uint8_t **live_table;     /* 0x71B878 */
    int32_t *live_table_count;/* 0x71BC60 */
    const uint8_t *type_table;/* 0xA04634, stride 0x1C */
} ow_create_globals;

struct ow_create_ops {
    int32_t (*call_regs)(uint32_t va, ow_cb_args *args);
    int32_t (*rand15)(void);
    /* [live+0x3C] vtable slot +0x14: EAX live, EDX parent idx,
     * EBX member, ECX live */
    void (*vcall14)(const uint8_t *live, int32_t parent_idx, int32_t member);
};

int32_t ow_unit_create(int32_t mis_index, int32_t squad_size,
                       int32_t player_flag, int32_t type,
                       int32_t side, int32_t formation,
                       const int32_t *pos, const uint16_t *angles,
                       int32_t ammo, const ow_create_globals *g,
                       const ow_create_ops *ops);

void ow_blow_tower(const ow_fx_globals *g, const ow_fx_ops *ops);
void ow_destroy_all_structures(const ow_fx_globals *g,
                               const ow_fx_ops *ops);

int32_t ow_trigger_match(const uint8_t *trig, const uint8_t *event);
void ow_trigger_fire(int32_t trigger_index,
                     const ow_action_globals *g,
                     const ow_action_ops *ops);
void ow_action_run(int32_t action_index, const ow_action_globals *g,
                   const ow_action_ops *ops);

int32_t ow_strcmp(const char *a, const char *b);
const char *ow_strrchr(const char *s, int32_t ch);
char *ow_strncpy(char *dst, const char *src, uint32_t n);

/* crt.c: rand (0x4C65D9) / srand (0x4C65FD), the Watcom
 * LCG seed = seed * 0x41C64E6D + 0x3039 returning
 * (seed >> 16) & 0x7FFF over the seed dword the caller
 * resolves (the game's per-thread pointer via 0x4C65CF);
 * a NULL seed yields 0 and srand is then a no-op, as in
 * the original. */
int32_t ow_rand(uint32_t *seed);
void ow_srand(uint32_t *seed, uint32_t value);

/* crt.c: rand_seed_ptr (0x4C65CF) - the Watcom
 * thread-data base from the import at [0x52DBAC]
 * plus 0x0C (the adapter makes the slot call). */
uint32_t *ow_rand_seed_ptr(void *thread_base);

/* render.c: depth_quantize (0x4D5DD0) and colour_lerp
 * (0x4D9084). depth_quantize maps an i32 depth by a mode
 * flag: mode set clamps to [1, 0xFFE]; mode clear biases
 * small positives (unless the 0x20 flag byte is set, or
 * the input is non-positive, passing it through) and
 * compresses the ranges [0x400,0x1000) >>2 +0x400,
 * [0x1000,0x4000) >>3 +0x700, >=0x4000 >>5 +0xD00, then
 * caps at 0xFFE. colour_lerp is a 5-stack-arg __stdcall
 * original (ret 0x14): t = (a-b)/(c-b) in float, each
 * 0xRRGGBB channel becomes fistp(c1 + (c2-c1)*t) with
 * round-to-nearest-even (the default control word;
 * float_round restores its chop mode), packed & 0xFF. */
typedef struct {
    const int32_t *mode;  /* 0x1291DA4 */
    const int32_t *bias;  /* 0x1291DAC */
    const uint8_t *flags; /* 0x13FAE25 */
} ow_depth_globals;

int32_t ow_depth_quantize(int32_t depth, const ow_depth_globals *g);
uint32_t ow_colour_lerp(float a, float b, float c, uint32_t colour1,
                        uint32_t colour2);

/* render.c: textures_clear (0x4D3F64): unless the D3D
 * path is enabled (0x4E729C), frees tracked allocs
 * (0x4FEE5C), then zeroes the 0x6000-byte texture slot
 * table at 0x12888F8 and the two dwords right after it
 * (+0x6000/+0x600C). The game's memset clone call is
 * done directly here. */
typedef struct {
    uint8_t *table; /* 0x12888F8 */
} ow_tex_globals;

typedef struct {
    int32_t (*call_regs)(uint32_t va, ow_cb_args *args);
} ow_render_ops;

void ow_textures_clear(const ow_tex_globals *g,
                       const ow_render_ops *ops);

/* render.c: texture_bind (0x4D3F98, name assigned from
 * behaviour): with the slot dword at 0x12888F8 +
 * index*48 zero, returns 0; otherwise scans the 512
 * 24-byte loaded entries at 0x128E908 for a key dword
 * equal to the index and, on the first hit, calls the
 * upload helper at 0x507C34 with EAX = 0x12858F8 +
 * index*24, EDX = index, EBX = entry+0xC, ECX =
 * entry+0x10, returning its result. No hit returns 0.
 * No direct callers were found in the binary. */
typedef struct {
    const uint8_t *slots;  /* 0x12888F8, stride 48 */
    const uint8_t *loaded; /* 0x128E908, stride 24 */
    const uint8_t *srcs;   /* 0x12858F8, stride 24 */
} ow_tex_bind_globals;

int32_t ow_texture_bind(int32_t index,
                        const ow_tex_bind_globals *g,
                        const ow_render_ops *ops);

/* render.c: the small renderer setters/getters -
 * render_set_clip_range (0x4D4DEC: float at
 * 0x52D1D8 = (float)EAX), render_set_lod_divisor
 * (0x4DF874: dword at 0x52D21C = EAX),
 * nuke_set_position (0x4E71DC:
 * copies the EDX vec3 to nuke+0x14), nuke_set_level
 * (0x4E723C: [nuke+0x48] = EDX>>1 signed, float at
 * +0x70 = (float)(that * qword scale at 0x524A88)),
 * d3d_is_enabled (0x4E729C: AL = render_mode_query
 * 0x4F0A24 != 0 - the original leaves the query
 * result in the upper bytes, callers read AL) and
 * display_is_565 (0x4E7C28: AL = byte 0x1353045). */
void ow_render_set_clip_range(float *clip_range, int32_t value);
void ow_render_set_lod_divisor(int32_t *lod_divisor, int32_t value);
void ow_nuke_set_position(uint8_t *nuke, const int32_t pos[3]);
void ow_nuke_set_level(uint8_t *nuke, int32_t level,
                       const double *scale);
int32_t ow_d3d_is_enabled(const ow_render_ops *ops);
int32_t ow_display_is_565(const uint8_t *flag);

/* render.c: the first COM-facing wrappers.
 * d3d_set_texture_filter (0x4F0D8C): cached-value
 * gate on the dword at 0x1355B34, then SetRenderState
 * (vtable +0x5C on the device at obj+0x28) for states
 * 0x11/0x12 with 2 (linear) or 1 (nearest), returning
 * the second call's result. d3d_release_device
 * (0x4F09AC): Release (vtable +8) and zero obj+0x44,
 * +0x48, the viewport at +0x2C (after DeleteViewport
 * +0x1C on the device when present), call 0x4D470C
 * with the EAX residue, then release the device at
 * +0x28; returns 0. ddraw_get_caps (0x4F024C): zero
 * the two 0x16C caps structs at out+0x16C/+0x2D8,
 * stamp their sizes, GetCaps (vtable +0x2C on
 * [obj+8]); on success extract four flag bits to
 * out+0x444..0x450 and return 0, else the error. */
typedef struct {
    int32_t (*set_render_state)(void *dev, int32_t state,
                                int32_t value);
    int32_t (*release)(void *com);
    int32_t (*delete_viewport)(void *dev, void *vp);
    int32_t (*get_caps)(void *dd, void *caps1, void *caps2);
    int32_t (*create_surface)(void *dd, const void *desc,
                              void *out_slot);
    int32_t (*create_clipper)(void *dd, void *out_slot,
                              int32_t outer);
    int32_t (*clipper_set_hwnd)(void *clip, void *hwnd);
    int32_t (*surface_set_clipper)(void *surf, void *clip);
    int32_t (*surface_get_clipper)(void *surf, void *out_slot);
    int32_t (*create_device)(void *d3d, const void *guid,
                             void *surf, void *out_slot);
    int32_t (*create_viewport)(void *d3d, void *out_slot);
    int32_t (*add_viewport)(void *dev, void *vp);
    int32_t (*set_viewport2)(void *vp, const void *data);
    int32_t (*set_current_viewport)(void *dev, void *vp);
    int32_t (*set_cooperative_level)(void *dd, void *hwnd,
                                     int32_t flags);
    int32_t (*restore_display_mode)(void *dd);
    int32_t (*get_window_long)(void *hwnd, int32_t index);
    int32_t (*set_window_long)(void *hwnd, int32_t index,
                               int32_t value);
    int32_t (*show_cursor)(int32_t show);
    int32_t (*set_display_mode)(void *dd, int32_t w, int32_t h,
                                int32_t bpp);
    int32_t (*get_attached_surface)(void *surf,
                                    const void *caps,
                                    void *out_slot);
    int32_t (*get_surface_desc)(void *surf, void *desc);
    int32_t (*create_material)(void *d3d, void *out_slot);
    int32_t (*material_get_handle)(void *mat, void *dev,
                                   void *out_slot);
    int32_t (*material_set)(void *mat, const void *data);
    int32_t (*viewport_set_background)(void *vp,
                                       int32_t handle);
    int32_t (*set_session_desc)(void *dp, const void *desc);
    int32_t (*dp_open)(void *dp, const void *desc,
                       int32_t flags);
    int32_t (*dp_close)(void *dp);
    int32_t (*dp_get_caps)(void *dp, void *caps, int32_t flags);
    int32_t (*get_session_desc)(void *dp, void *buf,
                                int32_t *size);
    int32_t (*query_interface)(void *com, const void *iid,
                               void *out_slot);
    int32_t (*get_device_caps)(void *dev, void *caps_pair);
    int32_t (*message_res)(int32_t which, int32_t arg);
    int32_t (*message_res3)(int32_t which, int32_t a, int32_t b,
                            int32_t c);
    int32_t (*call_regs)(uint32_t va, ow_cb_args *args);
    /* batch 127 additions, appended */
    int32_t (*get_client_rect)(void *hwnd, void *rect);
    int32_t (*client_to_screen)(void *hwnd, void *point);
    void *(*get_dc)(void *hwnd);
    int32_t (*get_system_metrics)(int32_t index);
    int32_t (*get_device_caps_gdi)(void *hdc, int32_t index);
    int32_t (*release_dc)(void *hwnd, void *hdc);
    int32_t (*dd_enumerate)(void *callback, void *ctx);
    int32_t (*dd_create)(const void *guid, void *out_slot,
                         void *outer);
    int32_t (*enum_display_modes)(void *dd, int32_t flags,
                                  void *desc, void *ctx,
                                  void *callback);
    /* batch 128 additions, appended */
    int32_t (*surface_blt)(void *dst, const void *dst_rect,
                           void *src, const void *src_rect,
                           int32_t flags, const void *fx);
    int32_t (*set_rect)(void *rect, int32_t left, int32_t top,
                        int32_t right, int32_t bottom);
    int32_t (*offset_rect)(void *rect, int32_t dx, int32_t dy);
    int32_t (*intersect_rect)(void *dst, const void *a,
                              const void *b);
    int32_t (*get_cursor_pos)(void *point);
    int32_t (*screen_to_client)(void *hwnd, void *point);
    int32_t (*find_device)(void *d3d, void *search,
                           void *out_desc);
    /* batch 131 additions, appended */
    int32_t (*addref)(void *com);
    int32_t (*dev_get_target_40)(void *dev, void *out_slot);
    int32_t (*surf_get_dd_90)(void *surf, void *out_slot);
    int32_t (*create_palette)(void *dd, int32_t flags,
                              const void *entries,
                              void *out_slot);
    int32_t (*surf_set_palette)(void *surf, void *pal);
    int32_t (*surf_set_colorkey)(void *surf, int32_t flags,
                                 const void *key);
    int32_t (*tex_get_handle_c)(void *tex, void *dev,
                                void *out);
    int32_t (*tex_load_14)(void *tex, void *src);
    int32_t (*call_regs10)(uint32_t va,
                           struct ow_cb_args10 *args);
    int32_t (*surface_is_lost)(void *surf);
    int32_t (*surface_restore)(void *surf);
    int32_t (*surface_flip)(void *surf, void *override, int32_t flags);
} ow_d3d_ops;

/* Software packet edges, 0x4FB868 and 0x4FB8B4. Both return EDX:EAX.
 * Points hold two signed 8-fraction-bit coordinates. Edge records have
 * stride 0x40, with the last dword left untouched. */
uint64_t ow_edge_ratio(int32_t n, int32_t d, int32_t vertical);
uint64_t ow_edge_prepare(uint8_t *edge, const uint8_t *p0,
                         const uint8_t *p1, int32_t *ebx_out);

/* 0x510790. The first seven fields are pointer values from the
 * executable. Bounds and flags include the selected view's offsets. */
typedef struct {
    uint8_t *tiles;          /* [0x52D3E0], 64 bytes per tile */
    uint8_t *rows;           /* [0x52D3E4], 16 bytes per row */
    const uint8_t *offsets;  /* [0x52D3F4], first tile per row */
    const uint8_t *masks;    /* [0x52D3F8], 8 bytes per mask */
    const uint8_t *bounds;   /* [0x13FAE2C] */
    const uint8_t *flags;    /* [0x13FAE30] */
    const uint8_t *view;     /* [0x13FAF5C] */
    uint32_t stamp;          /* [0x52D3EC] */
    int32_t *min_y;          /* 0x13FAF10 */
    int32_t *max_y;          /* 0x13FAF4C */
    uint32_t *covered;       /* 0x13FAE60 */
} ow_edge_scan_globals;

uint8_t *ow_edge_scan(uint8_t *edge, const ow_edge_scan_globals *g);

/* 0x4FBDE4. Solid tile queue. The bounds at view+0x44 are
 * exclusive right and left indices, in that order. */
typedef struct {
    uint8_t *tiles, *rows;
    const uint8_t *view;
    uint32_t *queue, *count;
    int32_t min_y, max_y;
    uint32_t stamp;
} ow_solid_queue_globals;

uint32_t ow_solid_queue(const ow_solid_queue_globals *g);

/* 0x510A10 (eight-byte pattern) and 0x510B90 (four-byte pattern). */
void ow_solid_fill(uint8_t *target, int32_t pitch, const uint32_t *queue,
                   int32_t count, const uint8_t *pattern, int wide);

/* 0x4FBF38. This pass indexes the fixed tables directly. The
 * selected view is the one indirect table, with its own +0x44 rows.
 * The queue stores 32-bit addresses and may already contain entries. */
typedef struct {
    uint8_t *tiles;           /* 0x13A6DC8 */
    uint8_t *rows;            /* 0x1361AB0 */
    const uint8_t *offsets;   /* 0x13A1EC0 */
    const uint8_t *view;      /* [0x13FAF5C] */
    const uint8_t *params;    /* 0x13FADD4 through 0x13FAF47 */
    uint32_t *queue;          /* 0x135C6B0 */
    uint32_t *count;          /* 0x13FAF18 */
    int32_t min_y, max_y;     /* [0x13FAF10], [0x13FAF4C] */
    uint32_t stamp;           /* [0x52D3EC] */
    uint32_t mmx, mode;       /* [0x52D3DC], [0x52D42C] */
} ow_textured_queue_globals;

int32_t ow_textured_queue(const ow_textured_queue_globals *g,
                           const ow_render_ops *ops);

/* 0x4FDF0C and 0x4FE084. Signed packet coordinates in EAX, EDX,
 * EBX and ECX. Return EDX:EAX. The direct path needs only the
 * first three fields and assumes the entire line fits the target. */
typedef struct {
    uint8_t *target;           /* [0x1329B14] */
    int32_t pitch;             /* [0x1329B10], bytes */
    const uint8_t *color;      /* word at 0x13FAF6E */
    const uint8_t *view;       /* [0x13FAF5C], inclusive clip at +0x24 */
    const uint8_t *offsets;    /* 0x13A1EC8, dword tile offset per row */
    uint8_t *tiles;            /* 0x13A6DC8, mask at +8 per tile */
} ow_sw_line_globals;

uint64_t ow_sw_line(int32_t x0, int32_t y0, int32_t x1, int32_t y1,
                    const ow_sw_line_globals *g);
uint64_t ow_sw_line_alt(int32_t x0, int32_t y0, int32_t x1, int32_t y1,
                        const ow_sw_line_globals *g);

/* Software A0 perspective tile passes. The queue entries are 32-bit
 * addresses. Both counts live in state and can already be nonzero. */
typedef struct {
    uint8_t *state;            /* 0x13FADD0 through 0x13FAF57 */
    const uint8_t *settings;   /* 0x52D3DC through 0x52D42F */
    uint8_t *tiles;            /* 0x13A6DC8 */
    uint8_t *rows;             /* 0x1361AB0 */
    const uint8_t *offsets;    /* 0x13A1EC0 */
    const uint8_t *view;       /* [0x13FAF5C] */
    uint32_t *regular;         /* 0x135C6B0 */
    uint32_t *overlap;         /* 0x13572B0 */
} ow_sw_perspective_globals;

int32_t ow_sw_perspective_lit(const ow_sw_perspective_globals *g,
                              const ow_render_ops *ops);
int32_t ow_sw_perspective_simple(const ow_sw_perspective_globals *g,
                                 const ow_render_ops *ops);
int32_t ow_sw_perspective_mask(const ow_sw_perspective_globals *g,
                               const ow_render_ops *ops);

/* 0x510D20, 0x511980, 0x512400 and 0x512FB0. Texture coordinates
 * and pointers in these 64-byte tiles belong to the 32-bit game. */
typedef struct {
    uint8_t *target;               /* [0x1329B14] */
    const uint8_t *texture;        /* [0x13FAE58], indexed bytes */
    const uint32_t *queue;         /* [0x52D3E8], tile addresses */
    int32_t count;                 /* 0x13FAF18 */
    uint32_t u_mask, v_mask;       /* 0x13FAE0C, 0x13FADFC */
    uint32_t pitch, after, skip;   /* 0x13FAE50, 0x13FAE3C, 0x13FAE48 */
    int keyed;                     /* bit 3 at 0x13FAE24 */
} ow_sw_texel_globals;

void ow_sw_draw_texture(const ow_sw_texel_globals *g, int mmx, int repeat);

/* Software A0 raster passes. Input EAX survives an empty queue.
 * The 32-bit pointers in each queue refer to the top left corner
 * of a tile, followed by the right and lower corners at +40/+1500. */
typedef struct {
    uint8_t *state;           /* 0x13FADD0 through 0x13FAF6D */
    const uint8_t *settings;  /* 0x52D3DC, tests at +0x30 and +0x34 */
    uint8_t *target;          /* [0x1329B14] */
    const uint32_t *regular;  /* 0x135C6B0 */
    const uint32_t *overlap;  /* 0x13572B0 */
    const uint8_t *dither;    /* 0x13566B0, 16-bit entries */
} ow_sw_raster_globals;

uint32_t ow_sw_draw_lit(uint32_t eax, const ow_sw_raster_globals *g);
uint32_t ow_sw_draw_overlap(uint32_t eax, const ow_sw_raster_globals *g);
uint32_t ow_sw_draw_mask(uint32_t eax, const ow_sw_raster_globals *g);

/* 0x4F9FC4. Dispatch a software packet after removing bit 1 of
 * its type. Every packet advances the edge stamp, even a line or
 * an unknown type. The scratch words include the two fill patterns. */
typedef struct {
    uint32_t *state;           /* 0x13FADC8 through 0x13FAF6F */
    uint32_t *stamp;           /* 0x52D3EC */
    uint8_t *edges;            /* 0x13A1FC0, 64 bytes per edge */
    const uint8_t *textures;   /* 0x12888F8, stride 0x30 */
    const uint8_t *materials;  /* 0x13290BC, stride 0x7C */
    uint32_t light, mode;      /* [0x52D410], [0x52D1F0] */
} ow_sw_packet_globals;

int32_t ow_packet_submit_software(const uint8_t *packet,
                                  const ow_sw_packet_globals *g,
                                  const ow_render_ops *ops);

/* 0x4F15B4. Direct3D transformed/lit vertices and texture caches. */
typedef struct ow_tl_vertex {
    float x, y, z, rhw;
    uint32_t diffuse, specular;
    float u, v;
} ow_tl_vertex;

typedef int32_t (*ow_draw_primitive_fn)(void *device, int32_t primitive,
                                        int32_t vertex_type, const void *data,
                                        uint32_t count, uint32_t flags);
typedef struct ow_d3d_packet_globals {
    uint8_t *state;             /* 0x1355B30 through 0x1355BBB */
    const uint8_t *handles;     /* 0x12858F8, stride 24 */
    const uint8_t *textures;    /* 0x12888F8, stride 48 */
    const ow_d3d_ops *ops;
    ow_draw_primitive_fn draw;
} ow_d3d_packet_globals;

int32_t ow_packet_submit_d3d(uint8_t *display, const uint8_t *packet,
                             int32_t ecx_in, const ow_d3d_packet_globals *g);

/* 0x4F0DEC. Blend caches at 0x1355B30, +0x50 and +0x54.
 * ECX passes through some cache hits. Stipple is [0x1355BA8]. */
int32_t ow_d3d_set_blend(const uint8_t *obj, int32_t mode,
                         int32_t ecx_in, uint8_t *state,
                         int32_t stipple, const ow_d3d_ops *ops);

typedef int32_t (*ow_surface_dc_fn)(void *surface, int32_t arg);
uint64_t ow_surface_dc(const uint8_t *display, int32_t arg, uint32_t surface,
                        ow_surface_dc_fn call);
/* 0x4CC630 and 0x4CC7A8, EDX:EAX. The transform also leaves
 * EBX = part + 0x18 on acceptance for the 0x4CCB00 callback. */
uint64_t ow_render_part_transform(uint8_t *part, uint8_t *out, int32_t force,
                                  const ow_render_ops *ops);
uint64_t ow_render_part_visible(const uint8_t *part, const int32_t *point,
                                const ow_render_ops *ops);

int32_t ow_view_words(uint8_t *out, const uint8_t *modes, int32_t index);

int32_t ow_render_scale(int32_t bits, int32_t *shift, float *scale);
int32_t ow_render_clip_integer(float limit);
int32_t ow_render_option(int32_t value, int32_t *slot);

int32_t ow_hud_clear_field(uint8_t *hud);
uint64_t ow_hud_set_triple(uint8_t *hud, int32_t x, int32_t y, int32_t z);
int32_t ow_view_setup(int32_t index, const int32_t args[6], uint8_t *modes,
                      const ow_screen_load_ops *ops);
int32_t ow_part_effects(uint8_t *parts, uint8_t *groups, const ow_render_ops *ops);
void ow_prepare_lights(uint8_t *lights, int32_t *visible, const int32_t *enabled,
                       const float *scale, const ow_render_ops *ops);
uint64_t ow_render_collect(int32_t context, int32_t index, uint8_t *state,
                           uint8_t *control, uint8_t *draws, uint8_t *mat_a,
                           uint8_t *mat_b, const ow_render_ops *ops);

int32_t ow_local_hud_pass(int32_t incoming, uint8_t *players, uint32_t target,
                          const ow_sound_ops *ops);
int32_t ow_local_hud_refresh(int32_t incoming, uint8_t *players,
                             const ow_sound_ops *ops);
int32_t ow_hud_view_packets(int32_t index, uint8_t *packets, uint8_t *view,
                            const ow_sound_ops *ops);
int32_t ow_sound_frame(int32_t state, uint8_t *fields, uint8_t *request,
                        uint8_t *pos, const int32_t *device, const ow_sound_ops *ops);
int32_t ow_sound_frame_38(uint8_t *fields, uint8_t *request, uint8_t *pos,
                           const int32_t *device, const ow_sound_ops *ops);
int32_t ow_sound_frame_positions(uint8_t *fields, uint8_t *request, uint8_t *pos,
                                  const int32_t *device, const ow_sound_ops *ops);

int32_t ow_impact_reset(uint8_t *pool);
int32_t ow_impact_first_free(const uint8_t *pool);
uint64_t ow_impact_spawn(int32_t count, int32_t type, const uint8_t *xyz,
                         uint8_t *pool, const ow_sound_ops *ops);
int32_t ow_impact_step(int32_t incoming, uint8_t *pool, const uint8_t *types,
                       const ow_sound_ops *ops);
uint64_t ow_impact_draw(int32_t renderer, const uint8_t *pool,
                        const uint8_t *types, const ow_sound_ops *ops);

int32_t ow_node_cycle(uint8_t *node, uint16_t ticks, const ow_render_ops *ops);
int32_t ow_node_bounce(uint8_t *node, uint16_t ticks, const ow_render_ops *ops);
int32_t ow_node_random(uint8_t *node, uint16_t ticks, const ow_render_ops *ops);
int32_t ow_node_weighted(uint8_t *node, uint16_t ticks, const ow_render_ops *ops);
uint64_t ow_node_delay(uint8_t *node, int32_t active, const ow_render_ops *ops);
uint64_t ow_node_command(uint8_t *node, int32_t command, uint16_t ticks,
                         const ow_render_ops *ops);

/* Frame buckets. The owner points to 4096 heads and holds tail
 * addresses from +0x4004. All stored addresses are game dwords. */
uint64_t ow_buckets_reverse(uint8_t *owner, int32_t count, uint8_t **current);
uint64_t ow_buckets_forward(uint8_t *owner, int32_t count, uint8_t **current,
                            const ow_render_ops *ops);
uint64_t ow_buckets_begin(uint8_t *owner, int32_t count, uint8_t **current,
                          const ow_render_ops *ops);
uint64_t ow_buckets_d3d(uint8_t *heads, int32_t edi, uint8_t *display,
                        const ow_render_ops *ops);
int32_t ow_buckets_draw(uint8_t *heads, int32_t edi, uint8_t *display,
                        const ow_render_ops *ops);
int32_t ow_buckets_device(uint8_t *heads, int32_t edi, uint8_t *display,
                          const ow_render_ops *ops);
int32_t ow_packet_draw(uint8_t *packet, uint8_t *display,
                       int32_t ecx_in, const ow_render_ops *ops);
int32_t ow_packet_device(uint8_t *packet, uint8_t *display,
                         int32_t ecx_in, const ow_render_ops *ops);
uint8_t *ow_view_slot_free(uint8_t *slots);
int32_t ow_view_parameters(uint32_t base, int32_t mode);

typedef struct {
    int32_t (*lock)(void *surface, void *rect, uint32_t *descriptor);
    int32_t (*unlock)(void *surface, void *address);
} ow_bucket_surface_ops;

/* Low dword is HRESULT. High dword models ECX on success.
 * The error path leaves ECX volatile at the original COM call. */
uint64_t ow_surface_lock(uint8_t *display, void *selected, uint32_t *out_target,
                         uint32_t *out_pitch, void *rect, uint32_t *target,
                         uint32_t *pitch, const ow_bucket_surface_ops *surface,
                         const ow_render_ops *ops);
int32_t ow_surface_unlock(const uint8_t *display, void *selected, void *address,
                          uint32_t *target, const ow_bucket_surface_ops *surface);

int32_t ow_backbuffer_lock(uint8_t *display, uint32_t *target, uint32_t *pitch,
                           const ow_bucket_surface_ops *surface,
                           const ow_render_ops *ops);
int32_t ow_backbuffer_unlock(const uint8_t *display, uint32_t *target,
                             const ow_bucket_surface_ops *surface);

/* View selection at 0x12D6CE0. The four rectangle fields are
 * signed pixel coordinates. Fill operations return the Blt result. */
int32_t ow_view_rect(int32_t index, int32_t *rect, const uint8_t *views);
uint32_t ow_fog_rgb(const uint8_t *fog);
int32_t ow_display_fill_rect(const uint8_t *obj, const int32_t *rect,
                             const uint8_t *fog, uint8_t layout,
                             const ow_d3d_ops *ops);
int32_t ow_display_fill_view(int32_t index, const uint8_t *obj,
                             const uint8_t *views, uint8_t layout,
                             const ow_d3d_ops *ops);

/* 0x4EEB28, 0x4EECBC, 0x4EFAEC. The caller's saved register
 * values are observable on the no-surface and no-draw paths. */
int32_t ow_display_release_surfaces(uint8_t *obj, int32_t edx_in,
                                    int32_t esi_in, uint32_t *count,
                                    const ow_d3d_ops *ops);
int32_t ow_display_restore(uint8_t *obj, int32_t edx_in,
                           const int32_t *d3d, const ow_d3d_ops *ops);
int32_t ow_display_present(uint8_t *obj, int32_t esi_in,
                           const int32_t *d3d, const ow_d3d_ops *ops);

/* render.c: scene dispatch at 0x4E7CCC and 0x4E7CFC. The
 * adapter supplies the relocated display object (0x1353B38).
 * The software begin at 0x4F9F98 also has a direct caller. */
int32_t ow_render_begin_scene(const uint8_t *display,
                              const ow_render_ops *ops);
int32_t ow_render_end_scene(const uint8_t *display,
                            const ow_render_ops *ops);

int32_t ow_transform_basis(const int32_t *m, int32_t *basis);
int32_t ow_transform_offset(const int32_t *m, int32_t *offset);
int32_t ow_transform_transpose(const int32_t *m, int32_t *out);
int32_t ow_transform_float_basis(const int32_t *m, float *basis);
int32_t ow_transform_float_offset(const int32_t *v, float *offset);
int32_t ow_mesh_slot(int32_t index, const int32_t *slots);
int32_t ow_display_flip_set(int32_t value, uint8_t *obj);
int32_t ow_display_change(int32_t mode, int32_t *state, uint8_t *obj,
                          const ow_d3d_ops *ops, int32_t (*flip)(void *));

/* 0x4D5BD4. Lists hold a signed count and 32-bit vertex pointers.
 * Clip to v[a] - v[b] >= 0 for op 1, v[a] + v[b] >= 0 otherwise.
 * The callers consume dst and state. EAX is a register residue. */
int32_t ow_clip_plane(const uint8_t *src, uint8_t *dst, int32_t a, int32_t b,
                      int32_t op, uint8_t *state, const float *clip_range);

int32_t ow_display_width(const uint8_t *obj);
int32_t ow_display_height(const uint8_t *obj);
int32_t ow_display_flip_gdi(const uint8_t *obj, int32_t (*flip)(void *));

/* Software viewport records at 0x13A21C0 and tiles at 0x13A6DC8. */
enum {
    OW_SW_COLS = 84, OW_SW_ROWS = 64, OW_SW_TILE = 0x40,
    OW_SW_VIEW = 0x1958, OW_SW_COUNT = OW_SW_COLS * OW_SW_ROWS
};
int32_t ow_sw_view_setup(uint8_t *views, uint32_t index, int32_t width,
                         int32_t height, int32_t left, int32_t right,
                         int32_t top, int32_t bottom);
int32_t ow_sw_view_select(uint32_t index, uint32_t base,
                          uint32_t *current, uint32_t *row_and_flag);
int32_t ow_sw_tiles_init(uint8_t *tiles);
int32_t ow_sw_tiles_pitch(int32_t pitch, uint8_t *tiles, uint8_t *steps);
int32_t ow_sw_tiles_begin(const uint8_t *view, uint8_t *tiles);
int32_t ow_sw_target_set(int32_t target, int32_t *slot);

int32_t ow_sw_begin_scene(uint16_t *mask, uint32_t *toggle,
                          const ow_render_ops *ops);

/* IDirect3DDevice2 slots reached at 0x4F0A58 and 0x4F0A7C. */
typedef struct {
    int32_t (*set_light_state)(void *dev, int32_t state,
                               int32_t value); /* +0x64 */
    int32_t (*begin_scene)(void *dev);         /* +0x28 */
    int32_t (*end_scene)(void *dev);           /* +0x2C */
} ow_scene_ops;

int32_t ow_d3d_begin_scene(const uint8_t *obj,
                           const ow_scene_ops *ops);
int32_t ow_d3d_end_scene(const uint8_t *obj,
                         const ow_scene_ops *ops);

int32_t ow_d3d_set_texture_filter(uint8_t *obj, int32_t value,
                                  int32_t *cached,
                                  const ow_d3d_ops *ops);
int32_t ow_d3d_release_device(uint8_t *obj,
                              const ow_d3d_ops *ops);
int32_t ow_ddraw_get_caps(uint8_t *obj, uint8_t *out,
                          const ow_d3d_ops *ops);

/* render.c: batch 110 - ddraw_create_surface
 * (0x4EEFC0: builds the 0x6C DDSURFACEDESC on the
 * stack - caps from stack0, back-buffer count from
 * stack1 setting flag 0x20, flags 1 or 7 by whether
 * width/height are both zero - CreateSurface
 * (vtable +0x18) into the EDX slot, surfaces counter
 * at 0x1355BB0 incremented on success),
 * ddraw_release_surface_4ef050 (releases *EDX when
 * the device exists, decrements the counter, zeroes
 * the slot), surface_attach_clipper (0x4EF354:
 * create clipper (vtable +0x10) into obj+0x20 when
 * absent forwarding EDX as the outer, SetHWnd
 * (+0x20) with [obj+0x54], message-box 0xB/0xC with
 * the HRESULT & 0xFFF on failures, then SetClipper
 * (+0x70) on [obj+0x0C]; the incoming ESI is the
 * return residue when nothing ran),
 * surface_detach_clipper_4ef3d4 (GetClipper +0x3C
 * into a dummy slot, SetClipper(NULL) on success,
 * release the stored clipper) and d3d_create_device
 * (0x4F08DC: CreateDevice +0x20 with the GUID at
 * obj+0x34 and surface [obj+0x14] into obj+0x28,
 * helper 0x4F06EC by VA, CreateViewport +0x18 into
 * obj+0x2C, AddViewport, the 0x2C viewport struct
 * (fild of [obj+0x58]/[obj+0x5C]) via SetViewport2
 * +0x44, SetCurrentViewport +0x34, then 0x4F0A8C and
 * d3d_viewport_setup by VA). */
int32_t ow_ddraw_create_surface(uint8_t *obj, void *out_slot,
                                int32_t width, int32_t height,
                                int32_t caps, int32_t back_buffers,
                                int32_t *counter,
                                const ow_d3d_ops *ops);
int32_t ow_ddraw_release_surface_4ef050(uint8_t *obj,
                                        int32_t *slot,
                                        int32_t *counter,
                                        const ow_d3d_ops *ops);
int32_t ow_surface_attach_clipper(uint8_t *obj, int32_t outer,
                                  int32_t esi_in,
                                  const ow_d3d_ops *ops);
int32_t ow_surface_detach_clipper_4ef3d4(uint8_t *obj,
                                         int32_t esi_in,
                                         const ow_d3d_ops *ops);
typedef struct {
    const void *helper_arg; /* 0x1355958 */
} ow_d3d_create_globals;

int32_t ow_d3d_create_device(uint8_t *obj,
                             const ow_d3d_create_globals *g,
                             const ow_d3d_ops *ops);

/* render.c: display_set_mode (0x4EED54) - see the
 * batch-111 ledger entry for the full flow. The mode
 * table triples are {EDX, EBX, ECX} as dumped. */
typedef struct {
    const int32_t *mode_count;  /* 0x1353BD8 */
    const int32_t *mode_table;  /* 0x1353BDC */
    const int32_t *d3d_flag;    /* 0x1355BB4 */
    int32_t *coop_cache;        /* 0x52D2C8 */
    const int32_t *disc_armed;  /* 0x12B20EC */
    const void *disc_jmp;       /* 0x12B20B8 */
    const ow_d3d_create_globals *create_g;
    int32_t *surf_counter;      /* 0x1355BB0 */
} ow_set_mode_globals;

int32_t ow_display_set_mode(uint8_t *obj, int32_t edx_in,
                            int32_t ebx_in, int32_t ecx_in,
                            const ow_set_mode_globals *g,
                            const ow_d3d_ops *ops);

/* render.c: batch 112 - display_set_fullscreen
 * (0x4EF420), its windowed twin at 0x4EF210,
 * display_create_flip_chain (0x4EF08C), the windowed
 * surface pair at 0x4EF2B8 and the ShowCursor gate
 * at 0x4EF1F0. See the ledger for the flows; the
 * globals bundle the shared display state. */
typedef struct {
    const int32_t *d3d_flag;     /* 0x1355BB4 */
    int32_t *coop_cache;         /* 0x52D2C8 */
    int32_t *surf_counter;       /* 0x1355BB0 */
    const int32_t *flag_1354028; /* flip-chain gate */
    const int32_t *flag_1355ba4; /* flip-chain gate */
    const int32_t *flag_1354020; /* back-buffer gate */
    const int32_t *disc_armed;   /* 0x12B20EC */
    const void *disc_jmp;        /* 0x12B20B8 */
} ow_display_globals;

int32_t ow_display_create_flip_chain(uint8_t *obj,
                                     const ow_display_globals *g,
                                     const ow_d3d_ops *ops);
int32_t ow_display_set_fullscreen(uint8_t *obj,
                                  const ow_display_globals *g,
                                  const ow_d3d_ops *ops);
int32_t ow_display_set_windowed_4ef210(uint8_t *obj,
                                       const ow_display_globals *g,
                                       const ow_d3d_ops *ops);
int32_t ow_display_surface_pair_4ef2b8(uint8_t *obj,
                                       const ow_display_globals *g,
                                       const ow_d3d_ops *ops);
int32_t ow_display_set_cursor_4ef1f0(uint8_t *obj, int32_t value,
                                     const ow_d3d_ops *ops);

/* render.c: d3d_viewport_setup (0x4F1098) - the
 * background material from the fog colour (0x4E1C5C
 * unpacked to bytes for the 0x4F11A0 helper by VA,
 * material at obj+0x44, handle onto the viewport's
 * background) and the white material at obj+0x48
 * whose handle lands at obj+0x4C. Only the two
 * CreateMaterial results gate the return. */
int32_t ow_d3d_viewport_setup(uint8_t *obj,
                              const double *byte_scale,
                              const ow_d3d_ops *ops);

/* render.c: d3d_set_background_colour_4f11a0
 * (0x4F11A0) - E_FAIL without the obj+0x44 material,
 * 0 without the viewport; else a 0x50 material with
 * diffuse = (EDX, EBX, ECX bytes) * (1/255) [0x524BE1]
 * and ramp 1, SetMaterial on obj+0x44, HRESULT kept. */
int32_t ow_d3d_set_background_colour_4f11a0(
    uint8_t *obj, int32_t red, int32_t green, int32_t blue,
    const double *byte_scale, const ow_d3d_ops *ops);

/* render.c: d3d_query (0x4F05B8) - zeroes the
 * 0x5C-byte renderer state at 0x1355B30, seeds its
 * defaults (incl. the texture-filter cache at +4 and
 * the fog byte from fog_get_colour 0x4E7E84 at +0x2C),
 * clears obj+0x24..+0x30, then QueryInterface
 * (vtable +0) for the IID at 0x526644 into obj+0x24.
 * d3d_release_all_4f06ac releases device, [obj+0x30]
 * and [obj+0x24]. d3d_get_device_caps_4f06ec fills
 * the EDX caps block (two 0xCC structs) and extracts
 * the flag dwords at +0x198.. with 0x20/0x100
 * defaults plus the two globals beside the state. */
int32_t ow_d3d_query(uint8_t *obj, uint8_t *state,
                     const void *iid, const ow_d3d_ops *ops);
int32_t ow_d3d_release_all_4f06ac(uint8_t *obj,
                                  const ow_d3d_ops *ops);
int32_t ow_d3d_get_device_caps_4f06ec(uint8_t *obj,
                                      uint8_t *dest,
                                      uint8_t *state,
                                      const ow_d3d_ops *ops);



/* render.c: render_mode_query (0x4F0A24: returns the
 * dword at 0x1355BB4 that d3d_is_enabled booleanises),
 * free_tracked_allocs (0x4FEE5C: frees each non-null
 * entry of the pointer list at 0x1356AB0 - the Watcom
 * free at 0x4F4BAF gets entry-0x2000 - nulling it, with
 * the count at 0x52D3F0 re-read per iteration and
 * zeroed at the end), convert_palette_alloc
 * (0x4FEE24: forwards EAX palette, EDX 0x20, EBX 0x100,
 * ECX [0x52D2AC] and stack args [0x52D428], [0x52D41C],
 * [0x52D420], [0x52D424] to 0x4FEDB8) and
 * pixel16_to_rgb (0x4E813C: 555 texel, or 565 when the
 * 0x1353045 byte is set, to 0x00RRGGBB with the low
 * bits zero-filled by the shifts). */
typedef struct {
    uint8_t **list;  /* 0x1356AB0 */
    int32_t *count;  /* 0x52D3F0 */
} ow_tracked_globals;

typedef struct {
    const int32_t *field_2ac; /* 0x52D2AC */
    const int32_t *field_41c; /* 0x52D41C */
    const int32_t *field_420; /* 0x52D420 */
    const int32_t *field_424; /* 0x52D424 */
    const int32_t *field_428; /* 0x52D428 */
} ow_palette_globals;

int32_t ow_render_mode_query(const int32_t *mode);
void ow_free_tracked_allocs(const ow_tracked_globals *g,
                            const ow_render_ops *ops);
int32_t ow_convert_palette_alloc(const void *palette,
                                 const ow_palette_globals *g,
                                 const ow_render_ops *ops);
uint32_t ow_pixel16_to_rgb(uint32_t texel, const uint8_t *is565);

/* mission.c: player_set_field (0x4750EC) - EAX record,
 * EDX value (type index), EBX field id. Stores the value
 * at record+0; a negative value just zeroes the words at
 * +0xC/+0xE. Otherwise the 40-byte table entry at
 * 0x529364 + 40*value fills record words +4/+6/+8/+0xC,
 * byte +0xA, shifted words at +0x1C/+0x1E (entry words
 * <<5), dwords +0x14 (entry dword <<5) and +0x20
 * (sign-extended entry word <<5), zeroes +0x10/+0x18
 * words and byte +0x34, sets word +0x1A to
 * (entry_dword20*60 / entry_dword24) + 1 and copies
 * +0xC to +0xE; finally one of 19 constant triples by
 * (unsigned) field id lands at +0x24/+0x28/+0x2C, with
 * out-of-range ids taking the all-zero case 8. Also
 * mission_end_queue (0x47AC6C) / _clear (0x47AC94) over
 * the 8-byte entries at 0x9549F8 (dword value +0, byte
 * kind +4) counted at 0x954A20 (cap 4): push increments
 * the count first, so entries 1..4 are used; clear
 * writes -1/0 into the slot after the current count
 * four times (as the original does), zeroes the flag
 * byte at 0x954A24 and the count. */
typedef struct {
    uint8_t *entries; /* 0x9549F8 */
    int32_t *count;   /* 0x954A20 */
    uint8_t *flag;    /* 0x954A24 */
} ow_end_queue_globals;

void ow_player_set_field(uint8_t *record, int32_t value,
                         int32_t field, const uint8_t *table);
void ow_mission_end_queue(int32_t kind, int32_t value,
                          const ow_end_queue_globals *g);
void ow_mission_end_queue_clear(const ow_end_queue_globals *g);

/* mission.c: game_reset_all (0x4359DC) - the
 * full-state reset: four zeroed dwords, the
 * fourteen-call reset cascade by VA (EAX threaded
 * through, as in the game), string_load for ids
 * 0x75F8..0x7606 into the 0x80-stride string block
 * at 0x656DB0 (size 0x40), mission_end_queue_clear,
 * three more calls, then the zeroing of the word at
 * 0x64AC34, the 0x101 dwords at 0x64B1DC.., the
 * stat tables (via its ecx/eax loop transcribed as
 * dumped), [0x64B1D8] and the 0x4A2CD8 tail call. */
typedef struct {
    int32_t *zero_b5e4;      /* 0x64B5E4 */
    int32_t *zero_b5e8;      /* 0x64B5E8 */
    int32_t *zero_af40;      /* 0x64AF40 */
    int32_t *zero_af3c;      /* 0x64AF3C */
    const int32_t *handle_slot; /* 0x12B20F8 */
    char *string_block;      /* 0x656DB0 */
    uint16_t *word_ac34;     /* 0x64AC34 */
    int32_t *block_b1d8;     /* 0x64B1D8 */
    int32_t *stat_a;         /* 0x656D4C */
    int32_t *stat_b;         /* 0x656D6C */
    int32_t *matrix_a;       /* 0x656B48 */
    int32_t *matrix_b;       /* 0x656C48 */
} ow_reset_all_globals;

void ow_game_reset_all(const ow_reset_all_globals *g,
                       const ow_sound_ops *ops,
                       const ow_string_load_ops *sops,
                       const ow_end_queue_globals *queue,
                       const void *insert_args);

/* mission.c: batch 104 - the small getters and net
 * forwarders. display_obj_47adc0 returns the fixed
 * object at 0x748534; its neighbour at 0x47ADC8
 * returns the dword at 0x5299C4. The 0x455578..
 * 0x455630 cluster forwards onto g_net (0x71BED4)
 * and the session object pointed to by [0x71EAFC]
 * (the adapter dereferences the slot per call): the
 * 4-byte field getters they jump to (0x4DB2EC +0x14,
 * 0x4DB2F0 +8, 0x4F5B40 +0x48, 0x4F6174 +0x50,
 * 0x4F617C +0x5C) are inlined here as dumped; the
 * find-by-id helpers (0x4F5BD4, 0x4F5C88, 0x4F5E5C)
 * stay by VA through call_regs (EAX=object, EDX=id). */
typedef struct {
    const uint8_t *g_net;        /* 0x71BED4 */
    const uint8_t *net_obj;      /* *[0x71EAFC] */
    const int32_t *dword_71eaa0; /* 0x71EAA0 */
} ow_net_fwd_globals;

void *ow_display_obj_47adc0(void *obj);
int32_t ow_global_47adc8(const int32_t *slot);

int32_t ow_net_game_active(const ow_net_fwd_globals *g);
int32_t ow_net_field8_4555d0(const ow_net_fwd_globals *g);
int32_t ow_net_global_4555bc(const ow_net_fwd_globals *g);
int32_t ow_net_field48_4555c4(const ow_net_fwd_globals *g);
int32_t ow_net_cond_4555a4(const ow_net_fwd_globals *g);
int32_t ow_net_cond_455584(int32_t id, const ow_net_fwd_globals *g,
                           const ow_sound_ops *ops);
int32_t ow_net_find98_4555dc(int32_t id,
                             const ow_net_fwd_globals *g,
                             const ow_sound_ops *ops);
int32_t ow_net_role_455630(int32_t id,
                           const ow_net_fwd_globals *g,
                           const ow_sound_ops *ops);
int32_t ow_net_local_player(const ow_net_fwd_globals *g,
                            const ow_sound_ops *ops);

/* mission.c: the session object's split-word pair
 * at +0x5C/+0x60/+0x6C (0x4F70E8 stores the dword
 * at +0x6C and splits it low->+0x60, high->+0x5C;
 * 0x4F7100 recombines through the dumped word
 * stores and returns the result) and its mutex
 * wrappers (0x4F714C waits on the handle at +0x208
 * with -1, 0x4F7164 releases it; both return the
 * API result in EAX, as in the game). */
typedef struct {
    int32_t (*wait_single)(void *handle, int32_t ms);
    int32_t (*release_mutex)(void *handle);
} ow_net_lock_ops;

void ow_net_split_4f70e8(uint8_t *obj, int32_t value);
int32_t ow_net_combine_4f7100(uint8_t *obj);
int32_t ow_net_lock_4f714c(const uint8_t *obj,
                           const ow_net_lock_ops *ops);
int32_t ow_net_unlock_4f7164(const uint8_t *obj,
                             const ow_net_lock_ops *ops);

/* mission.c: batch 105 - the session slot finders
 * (0x4F5B44..0x4F610C). All scan the 8 slot pointers
 * at obj+8+4*i for the first whose key field equals
 * the search value: checked variants range-check
 * the id to 0..7 and match [slot+0x0C], unchecked
 * variants match [slot+0] with any key. The match
 * breaks the loop by setting the counter to 8 (then
 * incrementing), which is the setters' return
 * residue: 9 on a match, 8 on an in-range miss, the
 * object pointer itself when a checked id is out of
 * range. Stride variants select among
 * [slot+0x118..0x124] by a 1..4 selector. */
uint8_t *ow_net_find_slot_4f5b44(const uint8_t *obj, int32_t id);
uint8_t *ow_net_find_slot_4f5b78(const uint8_t *obj, int32_t key);
uint8_t *ow_net_find98_4f5ba0(const uint8_t *obj, int32_t key);
uint8_t *ow_net_find98_4f5bd4(const uint8_t *obj, int32_t id);
uint8_t *ow_net_find18_4f5c14(const uint8_t *obj, int32_t key);
uint8_t *ow_net_find18_4f5c48(const uint8_t *obj, int32_t id);
int32_t ow_net_find0_4f5c88(const uint8_t *obj, int32_t id);
int32_t ow_net_findc_4f5cc8(const uint8_t *obj, int32_t key);
int32_t ow_net_find10_4f5cfc(const uint8_t *obj, int32_t id);
int32_t ow_net_find10_4f5d3c(const uint8_t *obj, int32_t key);
int32_t ow_net_stride_get_4f5d70(const uint8_t *obj, int32_t id,
                                 int32_t sel);
int32_t ow_net_stride_get_4f5dec(const uint8_t *obj, int32_t key,
                                 int32_t sel);
int32_t ow_net_find8_4f5e5c(const uint8_t *obj, int32_t id);
int32_t ow_net_find8_4f5e9c(const uint8_t *obj, int32_t key);
int32_t ow_net_set8_4f5ed0(uint8_t *obj, int32_t key,
                           int32_t value);
int32_t ow_net_setc_4f5f00(uint8_t *obj, int32_t key,
                           int32_t value);
int32_t ow_net_set10_4f5f30(uint8_t *obj, int32_t id,
                            int32_t value, int32_t flag);
int32_t ow_net_set10_4f5f8c(uint8_t *obj, int32_t key,
                            int32_t value, int32_t flag);
int32_t ow_net_mod10_4f5fdc(uint8_t *obj, int32_t id,
                            int32_t value, int32_t flag);
int32_t ow_net_mod10_4f6040(uint8_t *obj, int32_t key,
                            int32_t value, int32_t flag);
int32_t ow_net_stride_set_4f6098(uint8_t *obj, int32_t id,
                                 int32_t sel, int32_t value);
int32_t ow_net_stride_set_4f610c(uint8_t *obj, int32_t key,
                                 int32_t sel, int32_t value);

/* mission.c: batch 106 - display selector family
 * around [0x5299C4] (0x47ADD0 stores obj_a for a
 * nonzero selector else obj_b and returns the stored
 * pointer; 0x47ADE8/0x47ADFC are the sete/setne
 * tests against obj_b), the savegame name copy
 * (0x482590, the "outwars.sav" literal copied two
 * bytes at a time into EAX, returned), the
 * 0x4555F0 offline gate (session +0x5C when a net
 * game is active, else -1), the +0x68/+0xE8 string
 * field accessors over lstrcpyA, and net_start with
 * its two 0x455288/0x4552A4 neighbours and the
 * 0x455C84 packet send (role lookup through
 * ow_net_find8_4f5e5c, then 0x4DC328 with two stack
 * words). */
typedef struct {
    char *(*strcpy_fn)(char *dst, const char *src);
} ow_lstrcpy_ops;

int32_t ow_display_select_set_47add0(int32_t which, int32_t *slot,
                                     int32_t obj_a, int32_t obj_b);
int32_t ow_display_select_test_47ade8(const int32_t *slot,
                                      int32_t obj_b);
int32_t ow_display_select_test_ne_47adfc(const int32_t *slot,
                                         int32_t obj_b);
char *ow_savegame_name_482590(char *dst, const char *src);
int32_t ow_net_local_id_4555f0(const ow_net_fwd_globals *g);
char *ow_net_set_e8_4f6184(uint8_t *obj, const char *src,
                           const ow_lstrcpy_ops *ops);
uint8_t *ow_net_e8_4f6198(uint8_t *obj);
char *ow_net_set_68_4f61a0(uint8_t *obj, const char *src,
                           const ow_lstrcpy_ops *ops);

typedef struct {
    const void *init_arg;  /* 0x527E64 */
    const uint8_t *g_net;  /* 0x71BED4 */
    const void *app_guid;  /* 0x526734 */
    int32_t *started;      /* 0x527E6C */
} ow_net_start_globals;

int32_t ow_net_start(const ow_net_start_globals *g,
                     const ow_sound_ops *ops);
int32_t ow_net_notify_455288(int32_t eax_in, const int32_t *slot,
                             const ow_sound_ops *ops);
int32_t ow_net_set_slot_4552a4(int32_t value, int32_t *slot);
int32_t ow_net_close_455c84(int32_t in_eax, int32_t in_edx,
                            int32_t in_ebx,
                            const ow_net_fwd_globals *g,
                            const ow_sound_ops *ops);

/* mission.c: snd_exists_4d2ee4 (0x4D2EE4) - scans
 * the 50 {id, handle} records at 0x12855B8 for the
 * EDX id (gated on the byte at 0x1285594 being 0
 * and [0xFA38C8] nonzero), AL=1 only when the
 * matching record's handle is nonzero. The full
 * EAX residue is transcribed: the xor al,al /
 * mov al,1 exits keep the loop counter (or the
 * incoming EAX on the gated paths) in the high
 * bytes. */
typedef struct {
    const uint8_t *muted_flag;  /* 0x1285594 */
    const int32_t *sound_on;    /* 0xFA38C8 */
    const int32_t *records;     /* 0x12855B8: 50 x {id, handle} */
} ow_snd_exists_globals;

int32_t ow_snd_exists_4d2ee4(int32_t eax_in, int32_t id,
                             const ow_snd_exists_globals *g);

/* cd_find.c: insert_disc_4d9980 (0x4D9980) - the
 * fatal-exit dispatcher cd_require_disc's exit_fn
 * reaches: with no jmp_buf armed ([0x12B20EC]==0)
 * it simply returns (via the pop edx; ret stub at
 * 0x4D9520 balancing its entry push); armed, it
 * longjmps Watcom-style through 0x50BCC3 with
 * EAX=jmp_buf (0x12B20B8) and EDX=2. The core
 * returns the incoming EAX on the disarmed path;
 * the armed path never returns. */
typedef struct {
    const int32_t *armed;  /* 0x12B20EC */
    const void *jmp_buf;   /* 0x12B20B8 */
} ow_insert_disc_globals;

int32_t ow_insert_disc_4d9980(int32_t eax_in,
                              const ow_insert_disc_globals *g,
                              const ow_sound_ops *ops);

/* mission.c: batch 108 - the effect constructors at
 * 0x4E7020/0x4E70A0/0x4E7138 over the pool allocator
 * at 0x4E7258 (kept by VA; it takes no register
 * args). All three share the x87 prelude (two float
 * copies of the saved EBX/ECX, one squared) and the
 * 256.0 half-extent scale; 0x4E70A0 also scales the
 * position by 1/4096 into +0x60..+0x68. Stack words
 * follow the register args (ret 4 / ret 0xC). */
typedef struct {
    const double *scale_a;      /* 0x524A68 = 256.0 */
    const double *pos_scale;    /* 0x524A70 = 1/4096 */
    const double *scale_b;      /* 0x524A78 = 256.0 */
    const double *scale_c;      /* 0x524A80 = 256.0 */
} ow_nuke_globals;

uint8_t *ow_nuke_create_4e7020(const int32_t *pos, int32_t edx_in,
                               int32_t ebx_in, int32_t ecx_in,
                               int32_t stack0,
                               const ow_nuke_globals *g,
                               const ow_sound_ops *ops);
uint8_t *ow_nuke_create_4e70a0(const int32_t *pos, int32_t edx_in,
                               int32_t ebx_in, int32_t ecx_in,
                               int32_t stack0,
                               const ow_nuke_globals *g,
                               const ow_sound_ops *ops);
uint8_t *ow_nuke_create_4e7138(const int32_t *pos_a,
                               const int32_t *pos_b,
                               int32_t ebx_in, int32_t ecx_in,
                               int32_t stack0, int32_t stack1,
                               int32_t stack2,
                               const ow_nuke_globals *g,
                               const ow_sound_ops *ops);

/* mission.c: time_now_us (0x4CC318) - with the QPC
 * flag [0xF9000C] set, QueryPerformanceCounter
 * scaled by [0xF90004] through float_round chop to
 * int64, low dword returned (the flag is rewritten
 * with the call's BOOL result, as dumped); without
 * it, timeGetTime()*1000 in wrapping shift
 * arithmetic. */
typedef struct {
    int32_t *qpc_flag;        /* 0xF9000C */
    const double *qpc_scale;  /* 0xF90004 */
} ow_time_globals;

typedef struct {
    int32_t (*query_counter)(int32_t *lo, int32_t *hi);
    int32_t (*time_get_time)(void);
} ow_time_ops;

int32_t ow_time_now_us(const ow_time_globals *g,
                       const ow_time_ops *ops);

/* mission.c: 0x4CC38C, called at 0x47AB5E and 0x49C07C.
 * The frame_dt_ms getter reads only the low word of ticks. The
 * writer stores a full dword in 70 Hz units, not milliseconds. */
typedef struct {
    ow_time_globals time;
    const uint32_t *cap;       /* 0xF90000, display +0x68 or 70 */
    uint32_t *baseline_us;     /* 0xF8FFF8, also reset by 0x4CC564 */
    uint32_t *sample_us;       /* 0xF8FFFC */
    uint32_t *ticks;           /* 0x52CEC0 */
    uint32_t *scale;           /* 0x52CEC4 */
    uint32_t *previous_scale;  /* 0x52CEC8 */
    uint32_t *fps;             /* 0x52CECC, unclamped */
    float *frames_60hz;        /* 0xF8FFE8 */
    float *seconds;            /* 0xF8FFEC */
    uint32_t *frame_count;     /* 0xF8FFF0 */
    uint32_t *elapsed_us;      /* 0xF8FFF4 */
} ow_frame_clock_globals;

void ow_frame_clock_update(const ow_frame_clock_globals *g,
                           const ow_time_ops *ops);

int32_t ow_frame_rate(uint32_t elapsed, int32_t cap);

/* mission.c: net_session_update (0x4DA91C) - when
 * [obj+0x14] is set, fills the DPSESSIONDESC2 at
 * obj+0x2BD8 (size 0x50) from the inner object at
 * [obj+0x2BD4] through its 4-byte getters (inlined:
 * +0x54/+0x58/+0x64, string pointers +0x74/+0xF4,
 * the combined +0x5C/+0x60 pair, +0x68/+0x70) and
 * SetSessionDesc (vtable +0x7C on [obj+0x2BC4]).
 * 0x50C660 initializes a local 0x84-byte error frame before
 * the gate. Its EAX result on early return is register residue,
 * never a pointer to dereference after the frame is gone.
 * The string accessors beside it copy EDX through
 * lstrcpyA into +0xF4/+0x174 and return those
 * field pointers. */
int32_t ow_net_session_update(uint8_t *obj,
                              const ow_d3d_ops *ops);
char *ow_net_set_str_f4_4f7088(uint8_t *obj, const char *src,
                               const ow_lstrcpy_ops *ops);
uint8_t *ow_net_str_f4_4f709c(uint8_t *obj);
char *ow_net_set_str_174_4f70a4(uint8_t *obj, const char *src,
                                const ow_lstrcpy_ops *ops);
uint8_t *ow_net_str_174_4f70b8(uint8_t *obj);

/* mission.c: net_host (0x4DAA60) and net_join
 * (0x4DAF7C) - DPSESSIONDESC2 fills at obj+0x2BD8
 * (app GUID from [obj+0x2BC8], join also copies the
 * instance GUID from the EDX source desc +4), Open
 * (vtable +0x60, flags 2 create / 0x81 join), the
 * 0x4DB188 create-player step by VA, and the local
 * player registration sequence on [obj+0x2C28]
 * (reset/claim/bump helpers below, operator new
 * 0x18 + ctor 0x4F502C into obj+0x2C2C). Failures
 * release the DirectPlay object and zero
 * obj+0x2BC4/+0x0C/+0x14. On successful Open both host
 * paths call GetCaps (+0x38) on inner+0x248 with flags
 * zero before creating the local player. Join reads
 * the live session desc back (GetSessionDesc
 * +0x58, malloc'd) into the inner object fields. */
int32_t ow_net_host(uint8_t *obj, const char *desc_name,
                    const ow_lstrcpy_ops *sops,
                    const ow_d3d_ops *ops);
int32_t ow_net_host_4dacec(uint8_t *obj, int32_t f18,
                           int32_t f1c, int32_t f20, int32_t f24,
                           const char *name_f4,
                           const char *name_174,
                           const ow_lstrcpy_ops *sops,
                           const ow_d3d_ops *ops);

/* mission.c: net_init (0x4D9CB0) - zeroes the heads,
 * keeps the app GUID pointer at obj+0x2BC8, allocates
 * the 0x28/0x278/0x17C sub-objects (operator new +
 * ctors 0x4F7AC8/0x4F68AC/0x4F5898 by VA, the middle
 * one taking the GUID pointer in EDX), runs 0x4F7B40
 * on the first into obj+0x18, lstrcpy of the
 * 0x524A10 literal into obj+0x2B40, seeds the
 * 1/0 dword/word pattern at +0x2B00.., zeroes the
 * four 8-dword tables at 0x12B210C.. (skipping each
 * first slot, as dumped), returns obj. Its
 * 0x4D9E08 shutdown sibling destructs the four
 * sub-objects and double-releases the obj+0x2BC4/
 * +0x2BC0 interfaces. */
typedef struct {
    const char *name;        /* 0x524A10 */
    int32_t *tables;         /* 0x12B210C */
} ow_net_init_globals;

int32_t ow_net_init(uint8_t *obj, int32_t guid_ptr,
                    const ow_net_init_globals *g,
                    const ow_lstrcpy_ops *sops,
                    const ow_d3d_ops *ops);
int32_t ow_net_shutdown_4d9e08(uint8_t *obj,
                               const ow_d3d_ops *ops);
char *ow_net_set_name_4d9f08(uint8_t *obj, const char *src,
                             const ow_lstrcpy_ops *ops);
uint8_t *ow_net_name_4d9f1c(uint8_t *obj);
int32_t ow_net_join(uint8_t *obj, const uint8_t *src_desc,
                    const ow_lstrcpy_ops *sops,
                    const ow_d3d_ops *ops);
int32_t ow_net_player_reset_4f581c(uint8_t *player);
int32_t ow_net_player_claim_4f5844(uint8_t *player);
int32_t ow_net_player_bump_4f587c(uint8_t *player);

/* mission.c: particle_spawn (0x431EC8) - first free
 * 0x30-byte slot of the 100 at 0x6488F8 (live byte),
 * filled from the kind record (EBX low byte, signed)
 * at 0x649BB8 stride 0x18 (skipped when its +0x16
 * byte is 0), EDX low word at +4, kind byte +4 at +8,
 * position vec3 at +0x10; returns the slot or 0.
 * comet_spawn (0x486F60) builds its 0x44 spawn record
 * on the stack (rand by VA) and hands it to 0x4AA084. */
typedef struct {
    uint8_t *pool;       /* 0x6488F8 */
    const uint8_t *kinds; /* 0x649BB8 */
} ow_particle_globals;

uint8_t *ow_particle_spawn(const int32_t *pos, int32_t size,
                           int32_t kind,
                           const ow_particle_globals *g);
int32_t ow_comet_spawn(const int32_t *mission_global,
                       const ow_sound_ops *ops);

/* mission.c: player_take_hit (0x471C5C) - the per-unit
 * damage handler for health (+0x20), armor (+0x4604)
 * and hit effects. Transcribed over a model of
 * its overlapping stack frame ([esp+0x1A] dword /
 * [esp+0x1C] word alias); see the batch-121 ledger
 * entry for the flow. */
typedef struct {
    const double *scale;           /* 0x52208C = 0.667 */
    const int16_t *atan2_table;    /* 0x52D7A4 */
    const ow_particle_globals *particles;
    int32_t *g_fa265c;             /* 0xFA265C */
    int32_t *g_fa2684;             /* 0xFA2684 */
    uint8_t *g_fa2730;             /* 0xFA2730 */
    int32_t *g_748510;             /* 0x748510 */
} ow_hit_globals;

int32_t ow_player_take_hit(uint8_t *unit, int32_t edx_in,
                         int32_t ebx_in, int32_t ecx_in,
                         int32_t *view,
                         const ow_hit_globals *g,
                         const ow_sound_ops *ops);
char *ow_net_set_str_74_4f7074(uint8_t *obj, const char *src,
                               const ow_lstrcpy_ops *ops);

/* crt.c: strnicmp (0x500AE9) - the Watcom bounded
 * case-folding compare: A-Z fold by +0x20 only, the
 * result is the difference of the first differing
 * folded bytes, n == 0 (or a folded NUL on the second
 * string once equal) returns 0; n is tested at the
 * loop head, so a negative count runs to a NUL or a
 * difference like the original. */
int32_t ow_strnicmp(const char *a, const char *b, int32_t n);
const char *ow_crt_strstr(const char *haystack, const char *needle);

/* 0x4556F8 and 0x45576C..0x455990 read the settings pointer at
 * 0x71EAA8. The enum values are shifts in the dword at +0x68,
 * shared with the adapters in thunks.asm. */
typedef enum {
    OW_NET_BYTE0 = 0, OW_NET_MINUTES = 8, OW_NET_SCORE = 16,
    OW_NET_BIT27 = 27, OW_NET_BIT28, OW_NET_BIT29, OW_NET_BIT30, OW_NET_BIT31
} ow_net_rule;

int32_t ow_net_mode(const uint8_t *settings);
uint32_t ow_net_rule_read(const uint8_t *settings, ow_net_rule field);
uint8_t *ow_net_rule_write(uint8_t *settings, ow_net_rule field, int32_t value);
/* 0x455730 takes the separate session object at [0x71EAFC]. */
int32_t ow_net_slot_status(int32_t id, const uint8_t *session);

/* mission.c: net_player_present_455704 (0x455704) -
 * 1 when index is in 0..7 and net_find_slot_4f5b44
 * finds that id in the session object, else 0.
 * mission_load_assets (0x48CFB0) builds the unit-model
 * filename list at world+0xAA4 (0x12C stride, count at
 * world+0x140) from the 0x1C-stride setup records at
 * 0xA04630: the name index is (int8)rec[5] +
 * 2*(int8)rec[6] (gender + 2*class, from the unaligned
 * sar-0x18 loads at +2/+3) into the 10-entry pointer
 * table selected by world+0x138 (0 -> 0x529D88 "mj",
 * 1 -> 0x529DB0 "md", else 0x529D60 "ma"), with ".dpc"
 * appended (the game's sprintf "%s.dpc" with the
 * format at 0x523423); a name is appended only when no
 * existing entry matches under ow_strnicmp over the
 * shorter string. The solo path (net_game_active's
 * low byte zero, as dumped `test al,al`) visits
 * [0xA0462C]+1 records and zeroes rec[6] first when
 * the byte at 0xA045C4 is set; the net path visits 8
 * records gated per index by
 * net_player_present_455704. EDX is unused. */
typedef struct {
    const char *const *table_ma;  /* 0x529D60 */
    const char *const *table_mj;  /* 0x529D88 */
    const char *const *table_md;  /* 0x529DB0 */
    uint8_t *setup_records;       /* 0xA04630 */
    const int32_t *setup_count;   /* 0xA0462C */
    const uint8_t *clear_class;   /* 0xA045C4 */
} ow_load_assets_globals;

int32_t ow_net_player_present_455704(int32_t index,
                                     const ow_net_fwd_globals *g);
void ow_mission_load_assets(uint8_t *world,
                            const ow_load_assets_globals *g,
                            const ow_net_fwd_globals *net);

/* mission.c: batch 123 - the QMIXER sound-slot family.
 * The game imports QSound's QMIXER.dll; [0xFA38C8] is
 * the mixer session, [0xFA38C4] the channel, the byte
 * at 0x1285594 disables the family, and the 0x32
 * (id, wave) dword pairs live at 0x12855B8.
 * snd_load_4d2f20 (0x4D2F20): first pair with id -1
 * and wave 0 takes EBX's id (an id of -1 then returns
 * -1 untouched), QSWaveMixEnableChannel(session,
 * channel, 0, 0), the wave from the stdcall loader
 * at 0x4D363C (obj, session, path, 0, 0x10) by VA,
 * then QSWaveMixSetPolarPosition with a copy of the
 * 3 dwords at 0x12857A0; returns 0, or -1 when
 * disabled, sessionless or full (its only callers
 * are the two in sound_play_named, which treat 0 as
 * loaded). snd_free_4d31d4 (0x4D31D4, EDX slot, slot
 * unchecked as dumped): QSWaveMixFreeWave, a
 * once-only message 0x11 when the error is 0xB and
 * its QSWaveMixGetErrorText text matches error
 * 0x12's (shown flag at 0xFA3724), then the pair is
 * cleared to (wave 0, id -1); the early gates return
 * without clearing. snd_channel_done_4d32ac
 * (0x4D32AC): 1 when disabled or sessionless, else
 * QSWaveMixIsChannelDone(session, channel). */
typedef struct {
    const uint8_t *disabled;  /* 0x1285594 */
    int32_t *slots;           /* 0x12855B8: 0x32 (id, wave) pairs */
    const int32_t *session;   /* 0xFA38C8 */
    const int32_t *channel;   /* 0xFA38C4 */
    const int32_t *polar_pos; /* 0x12857A0: 3 dwords */
    uint8_t *error_shown;     /* 0xFA3724 */
    const int32_t *volume;    /* 0x13FAFDC (batch 124) */
    void *free_callback;      /* 0x4D2FF8 as data (batch 124) */
} ow_qmixer_globals;

typedef struct {
    int32_t (*enable_channel)(int32_t session, int32_t channel,
                              int32_t a3, int32_t a4);
    int32_t (*free_wave)(int32_t session, int32_t wave);
    int32_t (*get_error_text)(int32_t err, char *buf, int32_t size);
    int32_t (*get_last_error)(void);
    int32_t (*is_channel_done)(int32_t session, int32_t channel);
    int32_t (*set_polar_position)(int32_t session, int32_t channel,
                                  int32_t a3, const int32_t *pos);
    /* batch 124 additions, appended */
    int32_t (*get_play_position)(int32_t session, int32_t a1,
                                 int32_t *out_b, int32_t *out_a,
                                 int32_t flag);
    int32_t (*set_volume)(int32_t session, int32_t channel,
                          int32_t a3, int32_t volume);
    int32_t (*play_ex)(int32_t session, int32_t channel,
                       int32_t a3, int32_t wave, int32_t a5,
                       const int32_t *params);
    int32_t (*flush_channel)(int32_t session, int32_t channel,
                             int32_t a3);
    /* batch 176 addition, appended */
    int32_t (*stop_channel)(int32_t session, int32_t channel,
                            int32_t flags);
} ow_qmixer_ops;

int32_t ow_snd_load_4d2f20(int32_t obj, const char *path,
                           int32_t id,
                           const ow_qmixer_globals *g,
                           const ow_qmixer_ops *ops,
                           const ow_sound_ops *vops);
void ow_snd_free_4d31d4(int32_t slot, const ow_qmixer_globals *g,
                        const ow_qmixer_ops *ops,
                        const ow_sound_ops *vops);
int32_t ow_snd_channel_done_4d32ac(const ow_qmixer_globals *g,
                                   const ow_qmixer_ops *ops);

/* mission.c: batch 124 - the rest of the QMIXER
 * family. snd_free_callback_4d2ff8 (0x4D2FF8,
 * __stdcall (a1, a2, slot), ret 0xC, no direct
 * callers - QMIXER invokes it through the play
 * params below): when the channel is still playing
 * it reads QSWaveMixGetPlayPosition(session, a1,
 * &out_b, &out_a, 1) and keeps the wave while
 * a2 == out_b; otherwise it frees slot's wave and
 * clears the pair, with batch 123's error-0xB
 * report. snd_play_4d32e0 (0x4D32E0, EDX id; both
 * callers are in sound_play_named and keep EAX, so
 * the dumped EAX residues are returned: the
 * incoming object on the gates, the scan index on
 * a waveless match, found*8 on an empty found pair,
 * and the last error-block value after PlayEx):
 * first pair matching the id decides (waveless
 * match returns, no match at all leaves found at
 * its initial 0), QSWaveMixSetVolume(session,
 * channel, 0, [0x13FAFDC]/2), then
 * QSWaveMixPlayEx(session, channel, 0, wave, 0,
 * params) over a zeroed 9-dword params block
 * {0x24 at +0, the 0x4D2FF8 callback at +0xC,
 * the found index at +0x10}. snd_stop_4d34f0
 * (0x4D34F0): QSWaveMixSetVolume(..., 0, 0) then
 * QSWaveMixFlushChannel(session, channel, 0),
 * each with the error report. */
void ow_snd_free_callback_4d2ff8(int32_t a1, int32_t a2,
                                 int32_t slot,
                                 const ow_qmixer_globals *g,
                                 const ow_qmixer_ops *ops,
                                 const ow_sound_ops *vops);
int32_t ow_snd_play_4d32e0(int32_t obj, int32_t id,
                           const ow_qmixer_globals *g,
                           const ow_qmixer_ops *ops,
                           const ow_sound_ops *vops);
void ow_snd_stop_4d34f0(const ow_qmixer_globals *g,
                        const ow_qmixer_ops *ops,
                        const ow_sound_ops *vops);

/* mission.c: sound_activate (0x4D03D4, active=1) and
 * sound_deactivate (0x4D0488, active=0) preserve incoming EAX
 * and the device state if disabled or sessionless. Otherwise
 * QSWaveMixActivate(session, active) runs even on repeated
 * requests. Store active at 0x1285598 after error reporting,
 * including on failure. Return the final EAX of that path. */
typedef int32_t (*ow_qmix_activate_fn)(int32_t session, int32_t active);
int32_t ow_sound_set_active(int32_t eax_in, int32_t active, int32_t *state,
                            ow_qmix_activate_fn activate,
                            const ow_qmixer_globals *g,
                            const ow_qmixer_ops *ops,
                            const ow_sound_ops *vops);

/* angles.c: sin_4c51c4 (0x4C51C4) - the sine-only
 * sibling of ow_sin_cos over the same sintab table,
 * transcribed raw: a negative full-turn angle
 * normalizes to 0x1000 and reads table[-1] negated
 * (ow_sin_cos cleans that case up for its i16
 * inputs; this one's i32 sums can reach it). */
int32_t ow_sin_4c51c4(const int32_t *table, int32_t angle);

/* mission.c: lightning_sweep (0x4385C4) - per
 * 0xEC-byte record (live byte at +0) advances the
 * 0x1000-cycle phase at +0xD0 by 0x100 and writes
 * 17 points (3 dwords at rec+4 + i*0xC) interpolating
 * from the base vec at +0xE0 toward the target vec
 * pointed to at +0xDC with the exact x87 form
 * trunc((float)(d*i) * 0.0625f + base) per axis
 * (0x520ED0 = 0.0625, float_round chop). The signed
 * byte at +0xD8 selects the jitter: 1 adds
 * (rand() % half) - half/2 per axis on interior
 * points, half = max(trunc(ow_vec3_distance * 0.0625)
 * >> 1, 4); anything else adds
 * ow_sin_4c51c4(phase + i*0x100) >> 4 to z with the
 * end tapers (>>2 at i 1/15, >>1 at 2/14), >>3 when
 * the byte at +0xD4 is set and >>1 when phase >
 * 0x800. rand stays by VA (0x4C65D9). */
typedef struct {
    const int32_t *sin_table; /* 0x1329B18 */
} ow_lightning_sweep_globals;

void ow_lightning_sweep(uint8_t *recs, int32_t count,
                        const ow_lightning_sweep_globals *g,
                        const ow_sound_ops *vops);

/* mission.c: player_records_base_472714 (0x472714,
 * mov eax, 0x72365C; ret) and
 * mission_post_ramps_setup (0x435668) - the
 * post-load setup mission_start calls after
 * world_load_ramps (its symbol name is a Phase-1
 * guess; no ramps are touched). Entry register
 * values flow into the first VA calls exactly as
 * left by the caller, tracked through the body in
 * the core. Solo: one player-records-base entry is
 * appended to the 0x102-entry table at 0x64B1DC
 * (count 0x64B5E8, player count 0x64B5E4 capped at
 * 8) and 0x435AF8/0x46E010 run. Net: the 0x45577C
 * minute limit drives 0x486EFC + flag [0x64B5F8]=1 or
 * 0x486F28 + 0, 0x4557C4 picks 0x46E008/0x46E010,
 * 8 player records are appended (base + record
 * offset per player, stamp word at record+0x38),
 * then the 8 session slots are walked
 * (0x435C38 for non-local ids, 0x435AF8 for the
 * [session+0x50] local id, high word at
 * record+0x36 as EDX). Common tail: 0x422554,
 * the view-matrix field block at 0x64AE7C is
 * zeroed (angles words at +0x30) and rebuilt by
 * ow_angles_to_matrix, atmosphere bytes/dwords at
 * world+0x3BC0.. feed 0x4E1C1C,
 * ow_render_set_clip_range and 0x4DF840, and a
 * VA cascade (0x4E1A98, 0x46E4C0, 0x4A881C,
 * 0x4EDDE4, 0x4D4DC4, 0x4A8940, 0x4A8A30,
 * 0x411764, the stack-args 0x438244, 0x4E3FD0,
 * 0x4E405C, net-only 0x4666F0, world-byte-gated
 * 0x48619C, 0x46DF24, 0x4ED8B4, 0x485D94) ends
 * with the string_load 0x772 line into 0x657170. */
typedef struct {
    uint8_t *player_records; /* 0x72365C */
    int32_t *slot_table;     /* 0x64B1DC */
    int32_t *slot_count;     /* 0x64B5E8 */
    int32_t *player_count;   /* 0x64B5E4 */
    int32_t *net_flag;       /* 0x64B5F8 */
    uint8_t *world;          /* 0x9FF620 */
    uint8_t *fields;         /* 0x64AE7C */
    float *clip_range;       /* 0x52D1D8 */
    const int32_t *sin_table;/* 0x1329B18 */
    int32_t arg_64adc8;      /* value 0x64ADC8 */
    int32_t arg_64b090;      /* value 0x64B090 */
    uint8_t *byte_657130;    /* 0x657130 */
    char *string_buf;        /* 0x657170 */
    const int32_t *handle_slot; /* 0x12B20F8 */
} ow_post_load_globals;

uint8_t *ow_player_records_base_472714(uint8_t *records);
void ow_mission_post_ramps_setup_435668(
    int32_t eax_in, int32_t edx_in, int32_t ebx_in,
    int32_t ecx_in, const ow_post_load_globals *g,
    const ow_net_fwd_globals *net,
    const ow_sound_ops *vops,
    const ow_string_load_ops *sops,
    const void *insert_args);

/* render.c: ddraw_init (0x4EE4AC) - see the ledger
 * for the full flow. obj is the display device at
 * 0x1353B38 (+4 IDirectDraw, +8 IDirectDraw2,
 * +0x34 GUID dest, +0x50 renderer config, +0x54
 * HWND, +0x78 screen rect points, +0x88 bpp caps);
 * arg is the saved EDX software-renderer selector.
 * The cfg helpers (0x4F7620/0x4F76A0/0x4F7870/
 * 0x4F7848/0x4F781C), 0x4EEB28 and the mode sort
 * at 0x509431 stay by
 * VA; the message boxes go to 0x5023B0 by VA with
 * the dumped stack args. */
typedef struct {
    const int32_t *gate_135402c; /* 0x135402C */
    int32_t *d3d_flag;           /* 0x1355BB4 */
    int32_t *flag_1355ba4;       /* 0x1355BA4 */
    int32_t *coop_cache;         /* 0x52D2C8 */
    int32_t *mode_count;         /* 0x1353BD8 */
    uint8_t *caps_out;           /* 0x1353BD8 */
    uint8_t *state;              /* 0x1355B30 */
    const void *hal_iid;         /* 0x526674 */
    const void *dd2_iid;         /* 0x5265C4 */
    const void *d3d_iid;         /* 0x526644 */
    const uint8_t *window;       /* 0x1356430 */
    void *enum_callback;         /* 0x4F2DFC */
    void *modes_callback;        /* 0x4F0304 */
    int32_t sort_key;            /* value 0x4F0224 */
    const char *cfg_guid_name;   /* 0x524BBC */
    const char *cfg_renderer_name; /* 0x524BCC */
} ow_ddraw_init_globals;

int32_t ow_ddraw_init(uint8_t *obj, int32_t arg,
                      const ow_ddraw_init_globals *g,
                      const ow_d3d_ops *ops);

/* render.c: batch 128 - the windowed present and
 * the device probe the Phase-1 map merged into one
 * guess. surface_present_4f2bf4 (0x4F2BF4, the row
 * previously named d3d_probe_hardware) blits the
 * back surface to the window: a rect-gated copy to
 * the [0x1353B14] surface, cursor/client point
 * resolution for the destination origin (EDX a
 * surface override falling back to obj+0xC, EBX/
 * ECX the origin or both -1 for the cursor), then
 * SetRect/IntersectRect clipping against the
 * surface rect and the two IDirectDrawSurface::Blt
 * calls (vtable +0x14) that land the pixels and
 * stamp [0x1353B14]. dd_enumerate_probe_4f2de8 is
 * its 11-byte neighbour: DirectDrawEnumerateA(
 * dd_enum_probe_callback_4f2dfc, 0) preserving
 * ECX/EDX. The callback (0x4F2DFC, __stdcall
 * (guid, desc, name, ctx) ret 0x10) is the actual
 * hardware probe: throwaway DirectDrawCreate,
 * cooperative 8 on the live device, QI
 * IDirectDraw2 + IDirect3D2, FindDevice for the
 * HAL GUID (hardware when the returned desc byte
 * at +0x21 has any of 0x13), mode enumeration
 * into the device record at
 * devices[[0x135402C]] (0x508 stride from
 * 0x1354030, modes at +0xB4) between cooperative
 * 0x17/8, then - under the count cap of 5 - the
 * GUID copy (or zeros), hardware flag at +0xB0
 * and lstrcpyA name/desc into +0x10/+0x60; it
 * returns 0 only on the 0x887600DE create error. */
typedef struct {
    int32_t *surf_slot;   /* 0x1353B14 */
    int32_t *rect_a;      /* 0x1353B18 */
    int32_t *rect_b;      /* 0x1353B28 */
    int32_t *coop_cache;  /* 0x52D2C8 */
    int32_t *device_count; /* 0x135402C */
    uint8_t *devices;     /* 0x1354030, 0x508 stride */
    uint8_t *device;      /* 0x1353B38 */
    const void *dd2_iid;  /* 0x5265C4 */
    const void *d3d2_iid; /* 0x526644 */
    const void *hal_guid; /* 0x526674 */
    void *modes_callback; /* 0x4F0304 */
    void *enum_callback;  /* 0x4F2DFC */
    int32_t sort_key;     /* value 0x4F0224 */
} ow_present_globals;

void ow_surface_present_4f2bf4(uint8_t *obj, int32_t edi_in,
                               int32_t ebx_in, int32_t ebp_in,
                               const ow_present_globals *g,
                               const ow_d3d_ops *ops);
int32_t ow_dd_enumerate_probe_4f2de8(
    const ow_present_globals *g, const ow_d3d_ops *ops);
int32_t ow_dd_enum_probe_callback_4f2dfc(
    const void *guid, const char *desc, const char *name,
    void *ctx, const ow_present_globals *g,
    const ow_d3d_ops *ops);

/* tpc.c: dpc_tpc_load_named (0x48D3A8) - the standalone
 * environment-model loader (batch 129). Builds
 * "NAME.DPC"/"NAME.TPC" in two 40-byte frame buffers
 * (sprintf "%s.%s"), publishes the .dpc buffer as the
 * current data (setter 0x4DD420), reads the .tpc into
 * its buffer, and fills g_textures from slot 0 itself:
 * a bad "TCPM" magic or version other than 0x43 calls
 * the fatal at 0x500B3D with -1 and (as dumped) carries
 * on if it returns; the count is the signed 16-bit
 * word at +12. Per entry: pixel_mode = flags & 3;
 * flag-8 entries take pixels at rec+24+align4(pal_len)
 * and the palette at rec+24 (packed w/h after it),
 * plain entries take pixels at rec+24, packed w/h at
 * rec+20 and a NULL palette - 4 bytes earlier than
 * tpc_load reads them, kept as dumped. The palette is
 * scanned for a zero word (256 entries, written back
 * unchanged) into +0x10, then replaced through
 * 0x4FEDB8 (palette, 0x40, 0x100, 0x3F3F3F, stack
 * 0xFFFFFF/1.0f/1.0f/1.0f); for plain entries that
 * scan dereferences the stored NULL exactly like the
 * original (a latent bug the shipped files exercise).
 * The first entry's palette at rec+24 is expanded to
 * 768 RGB bytes at 0xF84734 ((w&0x1F)*2, (w&0x3E0)>>4,
 * ((w>>8&0x7C)<<8)>>9 per word). Records advance
 * 4 + align-down-4(size) with the signed sbb rounding.
 * Finally reads the .dpc and calls
 * environment_dpc_setup (0x4209A0) with the .tpc
 * timestamp dword at +8. No bounds checks, void. */
typedef struct {
    ow_texture *textures;   /* 0x12888F8 */
    uint8_t *tpc_buf;       /* 0xB8472C */
    uint8_t *dpc_buf;       /* 0xA0472C */
    uint8_t **current_data; /* 0x12B3970 */
    uint8_t *palette_rgb;   /* 0xF84734 */
} ow_dpc_tpc_named_globals;

typedef struct {
    int32_t (*call_regs)(uint32_t va, ow_cb_args *args);
    int32_t (*file_read_into)(void *buf, const char *path);
} ow_dpc_tpc_named_ops;

void ow_dpc_tpc_load_named(const char *name,
                           const ow_dpc_tpc_named_globals *g,
                           const ow_dpc_tpc_named_ops *ops);

/* mission.c: net_build_address (0x4D9F24) - builds a
 * DirectPlay compound address for the transport named
 * by record+0x94 (batch 130). DirectPlayLobbyCreate
 * (j_ord4 0x51D882, by VA through call_regs with stack
 * args 0,&lobby,0,0,0), QueryInterface for the lobby2
 * IID at 0x52F558, release of the first lobby, then
 * 24-byte {guid,len,data} elements on the frame: the
 * first is always the 0x52F568 GUID with a 16-byte
 * service-provider GUID as data; kind 1 (modem) adds
 * the 0x52F578 element over a copy of the string at
 * 0x524A11 and the 0x52F588 element over a copy of the
 * string at obj+0x2B40, kind 4 (TCP/IP) adds the
 * 0x52F598 element over a copy of obj+0x2B40, kinds 2
 * and others stop at one element (data 0x5262F4 or
 * the dword at record+0). String copies/measures go
 * through the [0x14106DC]/[0x14106E4] indirects
 * (length stored +1). CreateCompoundAddress (vtable
 * +0x38) is probed with a NULL buffer; only
 * 0x8877001E continues to the GlobalAlloc(0x42) /
 * GlobalLock pair through [0x1410678]/[0x1410684]
 * (NULL lock -> 0x8007000E) and the filling call.
 * Success stores buffer/size through EDX/EBX and
 * returns 0 WITHOUT releasing either lobby interface
 * (as dumped); failures free the buffer via
 * GlobalHandle/Unlock/Handle/Free
 * ([0x1410680]/[0x1410688]/[0x1410680]/[0x141067C]),
 * release both slots and return the failing
 * HRESULT. */
typedef struct {
    const void *lobby2_iid;  /* 0x52F558 */
    const void *elem_guid;   /* 0x52F568 */
    const void *modem_guid1; /* 0x52F578 */
    const void *modem_guid2; /* 0x52F588 */
    const void *tcpip_guid;  /* 0x52F598 */
    const void *sp_modem;    /* 0x526324 */
    const void *sp_tcpip;    /* 0x526304 */
    const void *sp_serial;   /* 0x5262F4 */
    const void *empty_str;   /* 0x524A11 */
} ow_net_addr_globals;

typedef struct {
    int32_t (*query_interface)(void *com, const void *iid,
                               void *out_slot);
    int32_t (*release)(void *com);
    int32_t (*create_compound_address)(void *lobby,
                                       const void *elements,
                                       int32_t count, void *out,
                                       int32_t *size);
    void (*tb_assign)(void *dst, const void *src);
    int32_t (*tb_measure)(void *text);
    void *(*global_alloc)(int32_t flags, int32_t bytes);
    void *(*global_lock)(void *handle);
    void *(*global_handle)(void *ptr);
    int32_t (*global_unlock)(void *handle);
    int32_t (*global_free)(void *handle);
    int32_t (*call_regs)(uint32_t va, ow_cb_args *args);
} ow_net_addr_ops;

int32_t ow_net_build_address(uint8_t *obj, void **out_addr,
                             int32_t *out_size,
                             const uint8_t *record,
                             const ow_net_addr_globals *g,
                             const ow_net_addr_ops *ops);

/* render.c: texture_upload_507c34 (0x507C34) - creates
 * the Direct3D texture for g_textures[index] into the
 * 24-byte dest record at EAX (batch 131). EBX/ECX point
 * at the two scale floats in the loaded entry. The
 * scale adjuster 0x5079B8 (by VA) normalizes both
 * floats in place, then scaled dims are
 * trunc(w / *EBX, h / *ECX) through float_round's
 * chop mode. Device chain: display+0x28 (the 4-byte
 * getter 0x4F0A50 read directly), vtable+0x40 out,
 * QI (IID 0x5265E4), release, vtable+0x90 out,
 * release both - the +0x90 result is kept and used as
 * the surface factory anyway (as dumped); any
 * failure in that chain, or a NULL factory, returns
 * 0. The record cleaner 0x508D8C runs (EBX 0x6C,
 * ECX 8), a 0x6C surface desc is built (flags low
 * word |= 0x1007, scaled h/w, 32 template bytes from
 * 0x13FB2B8 at +0x48, popcount of desc+0x64 into
 * dest+4, caps field +0x68), device caps come from
 * vtable+0xC into two 0xCC structs, surfaces come
 * from the factory's CreateSurface (+0x18): when
 * caps1+8 is nonzero a second surface goes straight
 * to dest+0xC with caps 0x4005000 and dest+0x14=1,
 * else the first surface is AddRef'd into dest+0xC
 * with dest+0x14=0. The pixel copy at 0x5081B4 (by
 * VA through call_regs10: EAX dest, EDX surface,
 * EBX pixels, ECX palette, 10 stack words) must
 * return 0. For pixel depth <= 8 the 256 palette words
 * expand to ARGB dwords ((w&0x1F)<<19 | (w&0x3E0)<<6
 * | (w&0x7C00)>>7, alpha FF when w&0x8000) and a
 * palette is created (+0x14, flags 0x44) into
 * dest+0x10 and SetPalette'd (+0x7C) on both
 * surfaces. With see_through set, SetColorKey
 * (+0x74, flags 8) uses {FF,FF} when desc+0x54 <= 8
 * (unsigned) else {0,0} - the latter only when
 * dest+4 (the popcount) is 0. Finally dest+0xC QIs
 * (IID 0x5266C4) into dest+8, vtable+0xC runs with
 * (device, dest) - the only tail call whose failure
 * is checked - and, when dest+0x14, the first
 * surface QIs to the same IID, feeds dest+8's
 * vtable+0x14 and is released; the first surface is
 * released and 0 returned. Checked failures run
 * 0x508D8C and return the failing HRESULT (kept in
 * ECX by the original). */
typedef struct {
    uint8_t *textures;        /* 0x12888F8, 0x30 stride */
    uint8_t *display;         /* 0x1353B38 */
    const void *surf_iid;     /* 0x5265E4 */
    const void *tex_iid;      /* 0x5266C4 */
    const void *desc_template;/* 0x13FB2B8 */
} ow_tex_upload_globals;

int32_t ow_texture_upload_507c34(uint8_t *dest, int32_t index,
                                 const float *scale_bx,
                                 const float *scale_cx,
                                 const ow_tex_upload_globals *g,
                                 const ow_d3d_ops *ops);

/* render.c: light_accumulate (0x4D6884) - walks the
 * 16 lights at 0x1329050 (stride 0x7C) into the three
 * float accumulators at 0x1291DC4/DC8/DD0 (batch
 * 132). All state is globals; no register inputs.
 * Entry zeroes the accumulators. Per light (+4/+8
 * zero or +0x48 <= 0 skips): type 0 (point, needs
 * +0xC set) measures squared distances from the
 * vertex list at [0x52D1B4] to the light position
 * (+0x54..5C): with +0x50 > 0 a vertex strictly
 * inside range (+0x6C) sets renderFlags 0x4000 and
 * the chosen-light slot 0x1291D2C and RETURNS at
 * once; otherwise a new best distance (starting
 * from 1e6f) sets the same flag/slot and keeps
 * scanning. Type 1 with [0x1291D78] 0x1C84/0x1C85
 * runs three sin-table blocks over the normals at
 * [0x1291D24] indexed by the unaligned dwords at
 * [0x1291D88]+2/+4/+6 (word*17 and dword*9 forms
 * with the [0x1291D5C]/[0x1291D60] offsets, plain
 * or doubled per block), clamped by bit pattern to
 * 8191.0f, positive sums scaled by 1/8192 and the
 * light intensity +0x70 into the accumulators.
 * Type 1 otherwise (renderFlags 0x20 clear) dots
 * the light direction (+0x60..68) with normals
 * scaled by 1/4096 (double) and intensity: face
 * form ([0x1291DCC] <= 1) adds (1 - f918/f_d80) *
 * -dot to all three when positive; per-corner
 * form walks the int16 cursor at [0x1291DC0] (three
 * indices with two advances per light) against
 * the f_918/f_94c/f_980 < f_d80 gates into single
 * accumulators. After all lights, any nonzero
 * accumulator magnitude sets renderFlags 0x80. */
typedef struct {
    const uint8_t *lights;    /* 0x1329050 */
    const int32_t *sin_table; /* 0x1329B18 */
    float *acc0;              /* 0x1291DC4 */
    float *acc1;              /* 0x1291DC8 */
    float *acc2;              /* 0x1291DD0 */
    int32_t *chosen;          /* 0x1291D2C */
    int32_t *render_flags;    /* 0x13FAE24 */
    const int32_t *mode_dcc;  /* 0x1291DCC */
    const int32_t *poly_78;   /* 0x1291D78 */
    const uint8_t *const *obj_88; /* 0x1291D88 */
    const uint8_t *normals;   /* [0x1291D24] */
    const int32_t *off_5c;    /* 0x1291D5C */
    const int32_t *off_60;    /* 0x1291D60 */
    const float *f_918;       /* 0x1291918 */
    const float *f_94c;       /* 0x129194C */
    const float *f_980;       /* 0x1291980 */
    const float *f_d80;       /* 0x1291D80 */
    const int16_t **cursor;   /* 0x1291DC0 */
    const uint8_t *normals2;  /* [0x1291D9C] */
    const uint8_t *vlist;     /* [0x52D1B4] */
    const float *f_const_a8;  /* 0x5248A8 = 1/8192 */
    const double *d_const_a0; /* 0x5248A0 = 1/4096 */
} ow_light_globals;

void ow_light_accumulate(const ow_light_globals *g);

/* mission.c: net_probe_providers (0x4F7900) - probes
 * each service-provider node in the list at obj+0
 * (count obj+0x10, current obj+8, next at node+0x98,
 * availability flag at node+0x8C) by trying
 * DirectPlayCreate (j_ord1 0x51D87C, by VA through
 * call_regs with stack args [node], &slot, 0)
 * (batch 133). obj+0x14 zero or count <= 0 returns
 * at once. The 0x88-byte frame error object is
 * initialized by 0x50C660 (EAX buffer) before the
 * walk; a failed create formats through 0x50C6CC
 * (EAX buffer, EDX the HRESULT), stores flag 0, and
 * any created object is closed (vtable +0x10) and
 * released (+8) with the slot zeroed; success
 * stores flag 1. NULL nodes still advance (reading
 * next through them would fault, as dumped: the
 * advance dereferences [obj+8]+0x98 unconditionally
 * after the first node). The count is re-read from
 * obj+0x10 for the loop bound each step. */
typedef struct {
    int32_t (*close_10)(void *com);
    int32_t (*release)(void *com);
    int32_t (*call_regs)(uint32_t va, ow_cb_args *args);
} ow_net_probe_ops;

void ow_net_probe_providers(uint8_t *obj,
                            const ow_net_probe_ops *ops);

/* motion.c: motion_read_bvh (0x415E54) - the BVH/PRN
 * to .mc motion converter (batch 134). EAX is the
 * file name; the stream object lives in the 0x1254
 * frame at ebp-0x4E (ebp = frame base - 0x82) and
 * the whole CRT stream family stays by VA
 * (0x4CEE94 open with stack [0x5271F4], 0x4CF030
 * token, 0x4CF124 int, 0x4CEFC4 double, 0x4CF180
 * alloc, 0x4CF188/0x4CF1B8/0x4CF1E0/0x4CF240/
 * 0x4CDEEC prn line machinery, 0x4CF2C8/0x4CF2FC
 * reopen pair, 0x4CF513 fopen, 0x4CF5FF write,
 * 0x4CF7E5 close, 0x4CDE64 stream teardown).
 * strcmp/strrchr go to their replaced cores.
 * A set stream state (frame+0x16 & 3) after open
 * tears down at once. Missing extensions are rejected.
 * The ".bvh" extension tokenizes: CHANNELS
 * adds to the channel count, Frames: allocates
 * count*channels doubles plus the row-pointer
 * table, Time: reads the frame time and flips to
 * bulk double reads until count*channels values
 * land (stream +0x16 & 4 ends any phase). The
 * ".prn" extension counts lines and doubles per
 * line through the state word behind the returned
 * stream pointers ([p]+4 adjusted +0x10 & 3),
 * allocates lines*last-count, rereads, and stamps
 * the frame time 1/30. Both require complete rows
 * of at least 57 doubles, scale the first three of
 * each by 1/12 and write a .mc in the working
 * directory (basename after the last
 * backslash, extension forced to "mc"): the frame
 * count (halved for the four stand files), then
 * per frame a *256 int16 triplet and 18 triplets
 * of -(d * 2048 / 180) at stride 0x18 from offsets
 * +0x20/+0x28/+0x18 (float_round's chop emulated
 * by truncation), stand files writing every
 * second frame. */
typedef struct {
    const char *ext_bvh;      /* 0x520698 */
    const char *tok_frames;   /* 0x52069D */
    const char *tok_time;     /* 0x5206A5 */
    const char *tok_channels; /* 0x5206AB */
    const char *ext_prn;      /* 0x5206B4 */
    const char *mode_wb;      /* 0x5206B9 */
    const char *stand_names[4]; /* 0x5206BC/D7/F2, 0x52070D */
    const int32_t *open_mode; /* 0x5271F4 */
    const double *k_794;      /* 0x520794 = 1/12 */
    const double *k_79c;      /* 0x52079C = 32 */
    const double *k_7a4;      /* 0x5207A4 = 8 */
    const double *k_7ac;      /* 0x5207AC = 2048 */
    const double *k_7b4;      /* 0x5207B4 = 1/180 */
} ow_bvh_globals;

typedef struct {
    int32_t (*call_regs)(uint32_t va, ow_cb_args *args);
} ow_bvh_ops;

void ow_motion_read_bvh(const char *name,
                        const ow_bvh_globals *g,
                        const ow_bvh_ops *ops);

/* render.c: textures_fit_memory (0x4D4024), batch 135 -
 * the D3D texture-fit pass. Builds the 512 loaded entries
 * (index, size = w*h*(bytes-per-pixel-word from 0x507BFC
 * / 8), fit, scales) at 0x128E908, sorts them with the
 * CRT qsort at 0x509431 (comparator 0x4D46B0: empty-fit
 * last, then truncate the scale product difference, then fit
 * descending), then per attempt (max 10 while uploads
 * report 0x8876017C/0x887602D1): frees live srcs
 * (0x508D84), shrinks entries (skipping textures with
 * the keep dword at +0x28) by the factor at 0x524858
 * while their scaled dimension reaches twice the
 * limits at 0x1355B0C/0x1355B10 and the total fit
 * exceeds the budget at 0x12857AC (reset to 0x8000000
 * and cached at 0x52D1A8/AC when the display size from
 * 0x4E72C8/0x4E72D4 changes), and uploads through the
 * progress bar (0x4E74F4/0x508F48/0x509148/0x4ECFC0/
 * 0x4E74C0 around 0x507C34, percent scaled by the
 * float at 0x52485C). On an out-of-memory upload the
 * budget becomes min(total, uploaded) -
 * (count-done)*reserve, reserve starting 0x100 and
 * doubling when a recompute changes nothing. All
 * game callees stay by VA through ow_render_ops (the
 * string_load text goes by VA to 0x4D9BB4 with its
 * four stack words); the 0x1850 frame is replicated
 * for the eax=frame callees (0x508E20 init, 0x508F18,
 * 0x508E3C, 0x5093A8, 0x508F48), float_round's chop
 * emulated by truncation. Pure register residues of
 * the original are zeroed (noted in the ledger).
 * Returns 0. */
typedef struct {
    uint8_t *textures;       /* 0x12888F8, stride 0x30 */
    uint8_t *srcs;           /* 0x12858F8, stride 0x18 */
    uint8_t *loaded;         /* 0x128E908, stride 0x18 */
    int32_t *budget;         /* 0x12857AC */
    void *bar_ctx;           /* 0x12857B0, by value */
    int32_t *last_w;         /* 0x52D1A8 */
    int32_t *last_h;         /* 0x52D1AC */
    const int32_t *max_w;    /* 0x1355B0C */
    const int32_t *max_h;    /* 0x1355B10 */
    const float *shrink;     /* 0x524858 */
    const float *prog_scale; /* 0x52485C */
    void *string_handle;     /* 0x12B20F8, by value */
    int32_t (*fit_cmp)(const uint8_t *, const uint8_t *); /* 0x4D46B0 */
    void *net_obj;           /* 0x71BED4, by value */
} ow_tex_fit_globals;

int32_t ow_texture_fit_compare(const uint8_t *a, const uint8_t *b);
int32_t ow_textures_fit_memory(const ow_tex_fit_globals *g,
                               const ow_render_ops *ops);

/* render.c: render_mesh (0x4D4EA4), batch 136 - the
 * per-mesh polygon loop of the software renderer.
 * EAX a0 (its +0x8008 dword is saved to state and
 * restored on exit, and is also the return value),
 * EDX mesh entries (stride 0x20), EBX count, ECX the
 * texture-table base for the 0x4C5554 bind call, one
 * unused stack word (ret 4). Works through the
 * render-state block at 0x1291D20 (kept byte-exact:
 * the frame scratch is replicated too, the original
 * reads overlapping unaligned words from it) and the
 * vertex pool at 0x1291910 (stride 0x34). Per mesh:
 * bind on texture change (0x4C5554), type gate via
 * 0x4E1AE4; per polygon: backface dot test, vertex
 * build for the <2 (sprite/point, with the 0x1C8D
 * sin wobble and 0x1C8C offsets) and >=3 paths
 * (vec3_xform_f16 / 0x4D7270, z min/max in state),
 * six plane clips through 0x4D5BD4 alternating the
 * ping/pong count pointers at 0x52D1B4/0x52D1B0,
 * depth value selection (the one fistp here uses
 * the default round-to-nearest, fist_nearest),
 * texture colour fetch (pixel16_to_rgb by VA), fog
 * (colour_lerp by VA with its five stack words),
 * light_accumulate by VA, then the software
 * (0x4D5E70 + 0x4D638C) or D3D (0x4D7950) draw.
 * All callees stay by VA through ow_render_ops;
 * pure register residues are zeroed (ledger). */
typedef struct {
    uint8_t *state;     /* 0x1291D20 */
    uint8_t *pool;      /* 0x1291910 */
    const uint8_t *textures; /* 0x12888F8, stride 0x30 */
    uint8_t **ping;     /* 0x52D1B4 */
    uint8_t **pong;     /* 0x52D1B0 */
    uint32_t *flags;    /* 0x13FAE24 */
    const float *clip_range;  /* 0x52D1D8 */
    const int32_t *fog_colour; /* 0x52D2AC */
    const float *f_52d414;
    const int32_t *v_52d410;
    const int32_t *v_52d1ec;
    const int32_t *v_52d1f0;
    const int32_t *v_52d1d4;
    const int32_t *v_52d1dc;
    const float *f_52d1e0;
    const int32_t *v_52d2a0;
    const double *k868; /* 0x524868 */
    const double *k870; /* 0x524870 */
    const double *k878; /* 0x524878 */
    const double *k880; /* 0x524880 */
} ow_render_mesh_globals;

/* 0x4D4E18 and 0x4D4E58 refresh the two screen bounds before drawing.
 * 0x4D7E70 consumes a sprite, line or polygon in the compact record format. */
int32_t ow_sprite_bounds(uint8_t *renderer, const uint8_t *packet, uint8_t *state,
                         const ow_render_ops *ops);
int32_t ow_mesh_bounds(uint8_t *renderer, const uint8_t *meshes, int32_t count,
                       const uint8_t *tex, int32_t arg, uint8_t *state,
                       const ow_render_ops *ops);
int32_t ow_sprite_submit(uint8_t *renderer, const uint8_t *packet, int32_t shift,
                         const ow_render_mesh_globals *g, const ow_render_ops *ops);

int32_t ow_render_mesh(uint8_t *a0, const uint8_t *meshes,
                       int32_t count, const uint8_t *tex_base,
                       int32_t stack_arg,
                       const ow_render_mesh_globals *g,
                       const ow_render_ops *ops);

/* The mesh loop and several other callers share these packet builders.
 * All pointers inside state, bucket lists and packet data are 32-bit.
 * The line case and the three software headers have different lengths.
 * A gradient pass can populate part of the next software packet before
 * the actual insertion, so preserve fields outside the selected layout. */
typedef struct {
    uint8_t *state;             /* 0x1291D20 */
    uint8_t *pool;              /* 0x1291910, stride 0x34 */
    const uint8_t *ping;        /* [0x52D1B4], count + vertex pointers */
    const uint32_t *flags;      /* 0x13FAE24 */
    const uint8_t *lights;      /* 0x1329050 */
    const float *view;          /* 0xF8D310 */
    const uint8_t *textures;    /* 0x12888F8 */
    uint8_t *bucket_owner;      /* [0x1355BC0], software tails at +0x4004 */
    int32_t device;             /* [0x1355BB4] */
    int32_t blend;              /* [0x1355BA8] */
    uint8_t pixel_layout;       /* [0x1353045] */
} ow_packet_globals;

/* 0x4D7270. Only the accepted case writes the selected corner's XYZ. */
int32_t ow_project_corner(int32_t index, const uint8_t *state,
                          const uint8_t *node, const float *view);
uint32_t ow_rgb_to_pixel16(uint32_t rgb, uint8_t layout); /* 0x4E8000 */
void ow_polygon_gradients(const ow_packet_globals *g);   /* 0x4D5E70 */
int32_t ow_packet_software(uint8_t *context, const ow_packet_globals *g);
int32_t ow_packet_d3d(uint8_t *context, const ow_packet_globals *g);

/* The point helper uses the state's vertex list. The segment helper
 * uses eight fixed pool slots. Both update the count only on success. */
int32_t ow_sprite_point(uint8_t *state, uint32_t *flags);
int32_t ow_sprite_segment(uint8_t *state, uint8_t *pool, uint32_t *flags);
int32_t ow_uv_pair(const uint8_t *state, const int32_t *table);
int32_t ow_uv_waves(const uint8_t *state, const int32_t *table, int32_t incoming);

/* render.c: render_hierarchy (0x4DDB1C), batch 137 -
 * the .dpc hierarchy walk. EAX object (matrix at
 * +0x24, position source at +0x18, per-depth
 * pointers from +0x24/+0x54/+0x84), EDX root node.
 * Explicit-stack DFS: 7-dword work records at
 * 0x12B3978 (node, depth index, pos xyz, counter,
 * shift; count 0x12D6A18, cap 1000 - pushes past
 * the cap overwrite the top slot without
 * advancing, as dumped), emitting draw items at
 * 0x12BA6D8 (count 0x12D6A1C). Cases by node
 * opcode byte: 0 mesh (visibility 0x4DE950 ret 8
 * then emit), 1 group, 2 LOD (distance vs
 * g_lodDivisor and the 0x12D6A40 shift, single
 * push when 0x12D6A50 set), 3 switch/state (byte
 * clears at node+[0x52D220]+0x10, helpers
 * 0x4DEF30/0x4DEFB0/0x4DF040/0x4DF0B4 by node+0xA),
 * 4 translate, 5 transform (mat3_mul_vec + the
 * 0x4C57DC/0x4C5500/0x4C55E8/0x4C5AA0 composition
 * into the four matrix stacks, depth 0x12D6A20
 * cap 400, the frame itself passed as scratch),
 * 9 select, 0xB zone (mat3_mul_vec plane tests,
 * inside/outside child), 0xC scale, 0xF group.
 * All callees stay by VA through ow_render_ops.
 * Returns 0 (the original's exit EAX is a case
 * residue). */
typedef struct {
    uint8_t *work;      /* 0x12B3978, stride 0x1C */
    uint8_t *draws;     /* 0x12BA6D8, stride 0x20 */
    uint8_t *depth_ptrs; /* 0x12D4FD8, stride 0x10 */
    uint8_t *mat_a;     /* 0x12C23D8, stride 0x30 */
    uint8_t *mat_b;     /* 0x12C6ED8, stride 0x30 */
    uint8_t *mat_c;     /* 0x12CB9D8, stride 0x30 */
    uint8_t *mat_d;     /* 0x12D04D8, stride 0x30 */
    int32_t *stack_n;   /* 0x12D6A18 */
    int32_t *draw_n;    /* 0x12D6A1C */
    int32_t *depth;     /* 0x12D6A20 */
    int32_t *counter24; /* 0x12D6A24 */
    const int32_t *lod_shift; /* 0x12D6A40 */
    const int32_t *mode48;    /* 0x12D6A48 */
    const int32_t *mode50;    /* 0x12D6A50 */
    const int32_t *render_shift; /* 0x52D218 */
    const int32_t *lod_divisor;  /* 0x52D21C */
    const int32_t *byte220;      /* 0x52D220 */
} ow_hierarchy_globals;

int32_t ow_render_hierarchy(uint8_t *obj,
                            const uint8_t *root,
                            const ow_hierarchy_globals *g,
                            const ow_render_ops *ops);

/* heightfield.c: hierarchy_collide (0x4E82E4), batch
 * 138 - the collision-side hierarchy walk. EAX
 * object (root node pointer at +0x160), EDX initial
 * position vec3, EBX movers base (0x20-stride
 * records), ECX extra squared-radius term.
 * Explicit-stack DFS over 0x20 records at
 * *[0x135304C] (count 0x1353050); the push helper
 * 0x4E81B0 (ret 8, cap 200) is reimplemented in C.
 * The walk runs while the remaining counter at
 * 0x1353734 is positive and returns after storing
 * the top record's +0x10 to 0x1353054 (also the
 * return value). Cases mirror render_hierarchy
 * with inverse transforms: 1 group (sphere test
 * inline, radius dword at node+0x10, 0xB504
 * always-visible above), 2 LOD bands on the raw
 * squared distance, 3, 4 translate (subtract), 5
 * transform (matrix pointer recorded into the
 * 0x1353058 array at the record's +0x10 index),
 * 8 mesh (zone-plane tests against every free
 * mover: the 0x135373C fast path for type -2,
 * sphere extension at node+9 with the by-hand
 * integer sqrt, 0x4C5140 normal extraction, the
 * two-point min-plane search, contacts written
 * into the mover record and deduped into the
 * 0x1353770 list), 9 select, 0xB zone, 0xC scale,
 * 0xF heightfield (ow_heightfield_point_test
 * called directly; plane depth vs -(0x32<<shift)
 * writes the contact). Mat3 family stays by VA.
 * Slot-transcribed: the 0x20C frame is replicated
 * and accessed by esp offset. */
typedef struct {
    uint8_t **stack_base; /* 0x135304C */
    int32_t *stack_n;     /* 0x1353050 */
    int32_t *saved4;      /* 0x1353054 */
    uint8_t *mat_ptrs;    /* 0x1353058 */
    uint8_t **vec98;      /* 0x1353698 */
    const int32_t *v369c; /* 0x135369C */
    uint8_t **movers;     /* 0x13536A0 */
    uint8_t *mover_vecs;  /* 0x13536A4 */
    uint8_t *cstate;      /* 0x1353734 */
    int32_t *dedup;       /* 0x1353770 */
    const int32_t *base_shift; /* 0x52D2B8 */
} ow_collide_globals;

typedef struct {
    int32_t (*call_regs)(uint32_t va, ow_cb_args *args);
} ow_collide_ops;

int32_t ow_hierarchy_collide(uint8_t *obj, const int32_t *pos,
                             uint8_t *movers, int32_t extra,
                             const ow_collide_globals *g,
                             const ow_collide_ops *ops);

/* mission.c: mission_run (0x47916C), batch 139 -
 * mission loop with briefing setup: five header strings, the
 * textbox at the frame base and the listbox at
 * 0x954B90, the misn\<name>a.txt load with the
 * undefa.txt fallback (sprintf 0x4EE38A by VA), the
 * per-mode (0x4556F8) intro lines and voice clips,
 * then the mission frame loop: the 0x954A00 timed
 * event queue (8-byte entries, byte result at
 * 0x954A24, shifted down on expiry) gates the exit
 * tail. The loop polls input, advances the simulation
 * (0x433F70) when active, and draws (0x4DF338).
 * Returns the queue result
 * byte. Slot-transcribed over the 0x8B8 frame; the
 * string_load uses the C core with the current
 * handle. Other calls use VAs (0x4E1444 through the
 * six-stack-word caller, the tick through the
 * pointer slot at 0x141056C). The dozen distinct
 * single-space literals the original passes to
 * listbox_add_item collapse to the first (0x5222B4);
 * the voice clip paths keep their own VAs. */
typedef struct {
    uint8_t *lb;        /* 0x954B74 (object at +0x1C) */
    uint8_t *queue;     /* 0x9549F0 */
    uint8_t *st29;      /* 0x5299C4 */
    uint8_t *st76;      /* 0x768574 */
    int32_t *frame_ctr; /* 0x748530 */
    void *const *string_handle_slot; /* 0x12B20F8 */
    const char *fmt_misn;  /* 0x522260 */
    const char *fmt_undef; /* 0x52226D */
    const char *mission_name; /* 0xA04608 */
    const char *blank;   /* 0x5222B4 */
    const int32_t *sound_state; /* 0xA045A4 */
    int32_t net_obj;    /* 0x71BED4 value */
    const int32_t *net_eaa8; /* 0x71EAA8 */
    uint8_t **net_eafc; /* 0x71EAFC */
    void *world_748534; /* 0x748534 */
    void *world_758554; /* 0x758554 */
    int32_t world_657714; /* 0x657714 value */
    const int32_t *display_flag; /* 0x1354028 */
    int32_t display_dev; /* 0x1353B38 value */
    const uint8_t *window; /* 0x1356430 */
    const int32_t *state_135638c; /* 0x135638C */
    const char *chat_prompt; /* 0x5223A1 */
    const char *chat_clear;  /* 0x522471 */
    const char *snd[18];
} ow_mission_run_globals;

typedef struct {
    int32_t (*call_regs)(uint32_t va, ow_cb_args *args);
    int32_t (*call_eax_stack6)(uint32_t va, int32_t eax_val,
                               const int32_t vals[6]);
    int32_t (*tick)(void);
} ow_mission_run_ops;

void ow_mission_pause_poll(const ow_mission_run_globals *g,
                           const ow_mission_run_ops *ops);
int32_t ow_mission_run(const ow_mission_run_globals *g,
                             const ow_mission_run_ops *ops,
                             const ow_string_load_ops *sops);

/* spt.c: main_menu_event_handler (0x4B6E9C), batch
 * 140 - the shelldb\main.spt screen handler: four
 * stack args (ret 0x10), only the low byte of arg0
 * (the command) is read. Commands 0xA-0xB set the
 * byte at 0xF850B0; command 0xC brackets a
 * sound_play (state word 0x7A to 0xFA265C) with two
 * 0x4CD22C calls; command 0x11 builds the help path
 * (0x4CE368 into a 504-byte buffer with the
 * 0x524037 name, stack words 1/0), reads the HWND
 * at 0x1356430 as at 0x50150C, and calls
 * the GOG help ShellExecute thunk 0x4CE8B6 with
 * stack (result, buffer, 0xB, 0) - the two NOPs
 * after it in the GOG build are preserved as
 * inaction. */
typedef struct {
    uint8_t *flag_b0;   /* 0xF850B0 */
    int32_t *sound_word; /* 0xFA265C */
    const char *chm_name; /* 0x524037 */
    const uint8_t *window; /* 0x1356430 */
} ow_menu_globals;

typedef struct {
    int32_t (*call_regs)(uint32_t va, ow_cb_args *args);
} ow_menu_ops;

void ow_main_menu_event_handler(int32_t arg0,
                                const ow_menu_globals *g,
                                const ow_menu_ops *ops);

/* mission.c: mission_loading_screen (0x48BAF0), batch
 * 141 - despite the name this is the WinMain body
 * (argc in EAX, argv in EDX, called once from the
 * CRT glue at 0x4D981E): .mml/.cmp state init
 * through 0x41EC88/0x41E6EC (both preserve EDX, so
 * 0xA045A4 receives the 0xA045A8 object address),
 * ddraw_init/display_set_field6c/display_set_mode
 * bring-up, then, on success, the GDI font build
 * (string ids through the replaced ow_string_load,
 * atoi 0x4F396B sizes, GetDC + EnumFontFamiliesA
 * with the game callback at 0x48DCC0 probing the
 * configured face then 0x7943/Verdana/Arial Bold/
 * Arial, three CreateFontA handles into
 * 0xA04720..), QSWaveMixSetRoomSize through the
 * QMIXER IAT slot, the command-line scan (- or /
 * then G/g to byte 0xF84731, N/n to byte
 * 0xF84730), then either the intro tail when the
 * mission name copied from 0x52334D still equals
 * the string at 0x52334E (the 300-byte movie
 * templates at 0x529DDC/0x529F08 through the
 * 0x500764 player gated on 0x4DA52C and both
 * switch bytes clear, SHELLDB\OUTLOGO.pcx through
 * the 0x4F3Exx loaders and the 0x48BA44 timed
 * wait) or the direct mission load (name to
 * 0xA04608, alloc/read/entities/free, fog from the
 * world fields like mission_start, units_load
 * with the never-set local flag byte, ramps, the
 * oasis04/05/07 remap, mission_run, and the
 * one-time audio init loop 0..28). Returns the
 * display error word, else 0 (the intro tail's
 * ECX residue collapses to 0). The FA265C word
 * keeps the 0x7B the original carries in ECX
 * across the ECX-preserving 0x4AE040/0x4B63A8/
 * 0x4CD22C calls. */
typedef struct {
    int32_t *state_slot;      /* 0xA045A4 */
    int32_t state_obj;        /* 0xA045A8 value */
    int32_t state_aux;        /* 0xA045AC value */
    int32_t mml_obj;          /* 0x647048 value */
    int32_t cmp_obj;          /* 0x64348C value */
    int32_t *display_slot;    /* 0x135638C */
    int32_t display_obj;      /* 0x1356390 value */
    int32_t display_dev;      /* 0x1353B38 value */
    int32_t *imm_ctx;         /* 0xF8472C */
    uint32_t *mouse;          /* 0x1355EE0, DirectInput object */
    const uint32_t *mouse_buttons; /* 0xFA2B4C, 0x4F3A04 result */
    uint8_t *cd_flag;         /* 0x1285594 */
    const char *gry_name;     /* 0x523329 */
    int32_t *sound_word;      /* 0xFA265C */
    int32_t *sound_zero;      /* 0xFA2668 */
    int32_t *fonts;           /* 0xA04720, 3 handles */
    void *const *string_handle_slot; /* 0x12B20F8 */
    const int32_t *qmfx_slot; /* 0xFA38C8 */
    const char *name_src;     /* 0x52334D */
    const char *name_cmp;     /* 0x52334E */
    uint8_t *flag_n;          /* 0xF84730 */
    uint8_t *flag_g;          /* 0xF84731 */
    int32_t net_obj;          /* 0x71BED4 value */
    int32_t *movie_avail;     /* 0x529DD8 */
    const uint8_t *movie1_tpl; /* 0x529DDC, 300 bytes */
    const uint8_t *movie2_tpl; /* 0x529F08, 300 bytes */
    int32_t pcx_vtbl;         /* 0x526778 value */
    const char *logo_pcx;     /* 0x52334F */
    int32_t *logo_done;       /* 0xF8C2D8 */
    char *mission_name;       /* 0xA04608 */
    uint8_t *rand_byte;       /* 0xA04635 */
    const void *startup_ptr;  /* 0x44425C */
    int32_t setup_obj;        /* 0xA045C8 value */
    uint8_t *world_struct;    /* 0x64B5FC */
    uint8_t **g_world;        /* 0x656B48 */
    char *rpc_path;           /* 0xA04120 */
    char *gpc_path;           /* 0xA040A0 */
    uint8_t *byte_f8c2d0;     /* 0xF8C2D0 */
    int32_t *inited;          /* 0xA043A0 */
    const int32_t *net_eaa8;  /* 0x71EAA8 */
    int32_t screen_obj;       /* 0xF84C18 value */
} ow_loading_globals;

typedef struct {
    int32_t (*call_regs)(uint32_t va, ow_cb_args *args);
    void (*call0)(uint32_t va);
    uint8_t *(*world_get)(void);           /* 0x4843D4 */
    int32_t (*imm_associate)(int32_t hwnd); /* game thunk 0x51D89A */
    int32_t (*get_dc)(void);
    void (*enum_fonts)(int32_t hdc, const char *face,
                       int32_t *found);     /* cb 0x48DCC0 */
    void (*release_dc)(int32_t hdc);
    int32_t (*create_font)(int32_t height, int32_t width,
                           int32_t weight, int32_t charset,
                           const char *face);
    void (*delete_object)(int32_t obj);
    void (*qmfx_room)(int32_t session);    /* IAT 0x1410964 */
    int32_t (*movie_play)(uint8_t *cfg, int32_t ebx); /* 0x500764 */
    void (*wait_pair)(int32_t a, int32_t b);          /* 0x48BA44 */
    void (*fog_range)(float range);                   /* 0x4E7EA8 */
    void (*fog_factors)(float x, float y, float z);   /* 0x4E7F2C */
} ow_loading_ops;

int32_t ow_mission_loading_screen(int32_t argc, char **argv,
                                  const ow_loading_globals *g,
                                  const ow_loading_ops *ops,
                                  const ow_string_load_ops *sops);

/* Batch 171: mission setup/cleanup, control destructors, scrollbar setup,
 * CD audio stop/query helpers, and in-game pause menu initialization. */

/* spt.c: 0x490A90 releases the four pictures initialized by 0x490A58.
 * 0x4A31D8 also owns a separate picture. Both return EDX:EAX.
 * Only the CRT calls use image VAs. Vtable entries are live pointers. */
typedef struct {
    uint64_t (*call_regs)(uint32_t addr, uint32_t eax, uint32_t edx);
    uint64_t (*call_pointer)(uint32_t target, uint32_t eax, uint32_t edx);
} ow_control_dtor_ops;

uint64_t ow_control_pictures_dtor(uint8_t *pictures,
                                  const ow_control_dtor_ops *ops);
uint64_t ow_textbox_dtor(uint8_t *record, uint32_t flags,
                         uint32_t textbox_vtable, uint32_t array_type,
                         const ow_control_dtor_ops *ops);

/* spt.c: listbox_scrollbar_setup (0x44A708) and listview_scrollbar_setup
 * (0x44DF2C). Configure child scrollbar geometry, copy owner handle, call
 * 0x48AD24 / 0x490DB0 / 0x48AB40, mark +0x230 = 1, and return child. */
uint8_t *ow_listbox_scrollbar_setup(uint8_t *record,
                                    const ow_spt_ctor_ops *ops);
uint8_t *ow_listview_scrollbar_setup(uint8_t *record,
                                     const ow_spt_ctor_ops *ops);

/* mission.c: live_object_release (0x453408). Walks slots[0..*count-1] at
 * 0x71B878 (*count at 0x71BC60), invoking vtable[0](obj, 2) on each non-NULL
 * entry, clearing each slot after the destructor, and re-reading *count each
 * iteration. Preserves incoming EAX when *count <= 0. */
typedef int32_t (*ow_live_dtor_fn)(uint32_t fn, uint32_t obj, uint32_t flags);
int32_t ow_live_object_release(int32_t eax_in, uint32_t *slots,
                               const int32_t *count,
                               ow_live_dtor_fn call_dtor);

/* mission.c: music_stop (0x4B59D0), cd_music_stop (0x4F96A0),
 * cd_audio_command (0x4F86C4), cd_has_audio_tracks (0x4F84A8), and
 * cd_music_available (0x4B629C). */
typedef struct {
    int32_t (*terminate_thread)(uint32_t handle, uint32_t code);
    uint32_t (*mci_send_command)(uint32_t dev, uint32_t msg,
                                 uint32_t flags, void *parms);
    int32_t (*mci_get_error_string)(uint32_t err, char *buf, uint32_t len);
} ow_cd_audio_ops;

int32_t ow_music_stop(int32_t *state_c028, int32_t *state_c1d4,
                      uint8_t *tracks_c080, uint32_t music_obj,
                      const ow_sound_ops *ops);
int32_t ow_cd_music_stop(uint8_t *cd_obj, const ow_sound_ops *ops);
int32_t ow_cd_audio_command(uint8_t *cd_obj, uint8_t cmd,
                            const ow_cd_audio_ops *ops,
                            const ow_sound_ops *vops);
uint64_t ow_cd_has_audio_tracks(const uint8_t *cd_obj, int32_t *out,
                                const ow_cd_audio_ops *ops);
int32_t ow_cd_music_available(uint8_t *cd_obj, const int32_t *cd_open_flag,
                              const int32_t *cd_track_word,
                              const ow_sound_ops *ops);

/* render.c: display_mode_count (0x4EED00) and font_text_height (0x4ED7C0). */
typedef struct {
    int32_t (*strlen_a)(const char *text);
    int32_t (*text_extent)(int32_t hdc, const char *text, int32_t len,
                           int32_t *size_xy);
    int32_t (*call_regs)(uint32_t va, ow_cb_args *args);
} ow_font_height_ops;

int32_t ow_display_mode_count(const int32_t *count);
int32_t ow_font_text_height(uint8_t *display, const char *text,
                            const ow_font_height_ops *ops);

/* mission.c: mission_menu_init (0x46BE14). Loads 17 shortcut keys, six pause
 * menus (selecting the CD vs no-CD audio menu template), fog/music toggles,
 * up to 10 display-mode strings, and measures line height. Always returns 0. */
typedef struct {
    void *const *string_handle_slot; /* 0x12B20F8 */
    uint8_t *shortcut_keys;          /* 0x7207C8, 17 bytes */
    uint8_t *menu_main;              /* 0x52858C */
    uint8_t *menu_audio;             /* 0x720E40, 0x290 bytes */
    const uint8_t *tpl_audio_cd;     /* 0x526A2C, 0x290 bytes */
    const uint8_t *tpl_audio_nocd;   /* 0x52679C, 0x290 bytes */
    uint32_t cb_audio_cd;            /* 0x46DA2C */
    uint32_t cb_audio_nocd;          /* 0x46DAD4 */
    uint8_t *menu_other[4];          /* 0x52886C, 0x528AFC, 0x528D8C, 0x52901C */
    uint8_t *toggle_fog;             /* 0x720B00 */
    const int32_t *fog_val;          /* 0x7207EC */
    uint32_t cb_fog;                 /* 0x46D958 */
    uint8_t *toggle_music;           /* 0x720CA0 */
    const int32_t *music_val;        /* 0xF8C218 */
    uint32_t cb_music;               /* 0x46DBC8 */
    uint8_t *menu_res;               /* 0x720960 */
    uint32_t cb_res;                 /* 0x46D540 */
    const uint8_t *display_modes;    /* 0x1353BDC, stride 12 */
    uint32_t display_dev;            /* 0x1353B38 */
    uint32_t font_obj;               /* 0x720808 */
    const uint32_t *audio_obj_slot;  /* 0xA045A4 */
    int32_t *menu_x;                 /* 0x7207F0 */
    int32_t *menu_y;                 /* 0x7207F4 */
    int32_t *menu_active;            /* 0x7207F8 */
    int32_t *menu_state_fc;          /* 0x7207FC */
    int32_t *menu_state_800;         /* 0x720800 */
    int32_t *menu_state_804;         /* 0x720804 */
    uint32_t *menu_current;          /* 0x720950 */
    int32_t *menu_item_h;            /* 0x720954 */
} ow_mission_menu_init_globals;

int32_t ow_mission_menu_init(const ow_mission_menu_init_globals *g,
                             const ow_sound_ops *ops,
                             const ow_string_load_ops *sops);

/* ---- Batch 172: mission cleanup, HUD, view getters, text draw ---- */

/* ff.c: file_size (0x4CE674). Opens via 0x4CE158, closes via 0x4CD6CC when
 * g_ffCurrent != NULL and g_ffCurrentFlag == 1, else CloseHandle. */
typedef struct {
    int32_t (*call_regs)(uint32_t va, ow_cb_args *args);
    void (*close_handle)(uintptr_t handle);
} ow_file_size_ops;

uint32_t ow_file_size(const char *path, void *const *ff_current,
                      const int32_t *ff_flag, const ow_file_size_ops *ops);

/* render.c: text_draw (0x4ECE34) and four pure view getters (0x4E0610,
 * 0x4E0630, 0x4E06D4, 0x4E1C8C). */
typedef struct {
    int32_t (*call_regs)(uint32_t va, ow_cb_args *args);
    int32_t (*strlen_a)(const char *text);
    uint32_t (*select_object)(int32_t hdc, uint32_t obj);
    uint32_t (*set_bk_color)(int32_t hdc, uint32_t color);
    uint32_t (*set_text_color)(int32_t hdc, uint32_t color);
    int32_t (*set_bk_mode)(int32_t hdc, int32_t mode);
    int32_t (*text_out)(int32_t hdc, int32_t x, int32_t y,
                        const char *text, int32_t len);
} ow_text_draw_ops;

int32_t ow_text_draw(uint8_t *display, uint8_t *style, const char *text,
                     int32_t x, int32_t y, int32_t font_id,
                     const ow_text_draw_ops *ops);
int32_t ow_view_scale_x(int32_t index, const int32_t *slots,
                        const uint8_t *views);
int32_t ow_view_scale_y(int32_t index, const int32_t *slots,
                        const uint8_t *views);
void ow_view_dimensions(int32_t *w, int32_t *h, const int32_t *slots,
                        const uint8_t *views);
void ow_view_center(int32_t index, int32_t *cx, int32_t *cy,
                    const int32_t *slots, const uint8_t *views);

/* mission.c: qmix_open_wave_search (0x4D363C). */
typedef struct {
    int32_t (*call_regs)(uint32_t va, ow_cb_args *args);
    int32_t (*open_wave)(int32_t session, const char *path,
                         int32_t a3, int32_t flags);
} ow_qmix_open_wave_ops;

typedef struct {
    const uint8_t *disabled;     /* 0x1285594 */
    const int32_t *search_count; /* 0xFA2B6C */
    const char *const *dirs;     /* 0xFA2B70 */
    const int32_t *types;        /* 0xFA2BD4 */
} ow_qmix_open_wave_globals;

int32_t ow_qmix_open_wave_search(int32_t session, const char *rel_path,
                                 int32_t a3, int32_t flags,
                                 const ow_qmix_open_wave_globals *g,
                                 const ow_qmix_open_wave_ops *ops);

/* mission.c: pickups_draw (0x46E184). */
typedef struct {
    const int16_t *count_word; /* 0x7210D0 */
    uint8_t *records;          /* 0x721158, stride 0x94 */
} ow_pickups_draw_globals;

int32_t ow_pickups_draw(uint8_t *display_obj, const ow_pickups_draw_globals *g,
                        const ow_sound_ops *ops);

/* mission.c: nuke_clear (0x4E71CC) and particles_step (0x431F88). */
uint8_t *ow_nuke_clear(uint8_t *nuke);
void ow_particles_step(int32_t dt, uint8_t *slots, const ow_sound_ops *ops);

/* mission.c: countdown_draw (0x437238). */
typedef struct {
    int32_t *visible;           /* 0x65716C */
    const int32_t *mins;        /* 0x657164 */
    const int32_t *secs;        /* 0x657168 */
    const char *label;          /* 0x657170 */
    const char *fmt_countdown;  /* 0x520EB0 ("%s: %02d:%02d") */
    uint8_t *style;             /* 0x64AF48 */
    const uint8_t *status_flag; /* 0x64AF44 */
    const char *status_lines;   /* 0x656DB0, 5 x 0x80 */
    const char *status_line5_a; /* 0x657030 */
    const char *status_line5_b; /* 0x6570B0 */
} ow_countdown_draw_globals;

void ow_countdown_draw(const ow_countdown_draw_globals *g,
                       const ow_sound_ops *ops);

/* mission.c: hud_view_project_offset (0x4ADFF4), hud_reticle (0x4ADB58),
 * player_camera_update (0x474CC0). */
int32_t ow_hud_view_project_offset(const int32_t *a, const int32_t *mat,
                                   const int32_t *b, int32_t *out,
                                   int32_t *saved_xy, const ow_sound_ops *ops);

typedef struct {
    uint8_t *packets; /* 0xF89BE8, stride 0x40 per slot */
    uint8_t *state;   /* 0xF89C28: +0 w, +2 h, +4 cx, +8 cy, +C x0, +E x1, +10 y0, +12 y1 */
} ow_hud_reticle_globals;

void ow_hud_reticle(int32_t slot, int32_t *vec, int32_t mode,
                    const ow_hud_reticle_globals *g, const ow_sound_ops *ops);

void ow_player_camera_update(int32_t player_idx, int32_t *out_vec,
                             uint8_t *players, const ow_sound_ops *ops);

/* mission.c: player_hud_message_push (0x4740E4), hud_msg_set (0x441614),
 * player_hud_message_tick (0x474354). */
void ow_player_hud_message_push(uint8_t *player, const char *text,
                                const ow_sound_ops *ops);

typedef int32_t (*ow_lstrcpy_a_fn)(char *dst, const char *src);
int32_t ow_hud_msg_set(uint8_t *hud, const char *text, int32_t line,
                       ow_lstrcpy_a_fn lstrcpy_a);

typedef struct {
    const char *empty0; /* 0x522095 */
    const char *empty1; /* 0x522096 */
    const char *empty2; /* 0x522097 */
} ow_hud_msg_tick_globals;

int32_t ow_player_hud_message_tick(uint8_t *player, int32_t dt,
                                   const ow_hud_msg_tick_globals *g,
                                   const ow_sound_ops *ops);

/* mission.c: hud_panel_bg_draw (0x43DABC) and hud_overlay_draw (0x442644). */
void ow_hud_panel_bg_draw(uint8_t *panel, const ow_sound_ops *ops);

typedef void (*ow_hud_sub_draw_fn)(uint32_t fn, uint32_t sub, uint32_t vt);
void ow_hud_overlay_draw(uint8_t *hud, ow_hud_sub_draw_fn call_sub,
                         const ow_sound_ops *ops);

/* mission.c: binding_key_code (0x4F36FC) and mission_hotkeys_poll (0x46E714). */
uint32_t ow_binding_key_code(uint32_t action, int32_t slot,
                             const uint8_t *bindings);

typedef struct {
    int32_t *hotkey_slot;       /* 0x748518 */
    const int32_t *clear_gate;  /* 0x748514 */
    const uint8_t *player_flag; /* 0x727C8B, stride 0x48E4 */
} ow_mission_hotkeys_globals;

void ow_mission_hotkeys_poll(int32_t player_idx,
                             const ow_mission_hotkeys_globals *g,
                             const ow_sound_ops *ops);

/* ---- Batch 173: view transform/setup, pause menu, particles draw ---- */

/* render.c: view_scale_set_4c576c (0x4C576C), view_center_set_4c56b0 (0x4C56B0). */
typedef struct {
    int32_t *ix; /* 0xF8D348 / 0xF8D340 */
    int32_t *iy; /* 0xF8D34C / 0xF8D344 */
    float *fx;   /* 0xF8D358 / 0xF8D350 */
    float *fy;   /* 0xF8D35C / 0xF8D354 */
} ow_view_proj_set_globals;

void ow_view_scale_set_4c576c(int32_t sx, int32_t sy,
                              const ow_view_proj_set_globals *g,
                              const ow_render_ops *ops);
void ow_view_center_set_4c56b0(int32_t cx, int32_t cy,
                               const ow_view_proj_set_globals *g,
                               const ow_render_ops *ops);

/* render.c: view_frustum_init_4e0d04 (0x4E0D04), view_zoom_4e11b0 (0x4E11B0),
 * view_setup_4e1498 (0x4E1498), view_transform_4e1750 (0x4E1750). */
typedef struct {
    const int32_t *disp_w; /* 0x52D284 */
    const int32_t *disp_h; /* 0x52D288 */
    uint8_t *views;        /* 0x12D6D6C, stride 0x94 */
    float *trig_f;         /* 0x12D7340, 6 floats: r_h, r_v, ch, sh, cv, sv */
    int32_t *trig_q12;     /* 0x12D7358, 4 ints: c_h, s_h, c_v, s_v */
} ow_view_frustum_globals;

int32_t ow_view_frustum_init_4e0d04(int32_t index, const int32_t args6[6],
                                    const ow_view_frustum_globals *g);

typedef struct {
    const int32_t *disp_w; /* 0x52D284 */
    const int32_t *disp_h; /* 0x52D288 */
    uint8_t *views;        /* 0x12D6D6C, stride 0x94 */
} ow_view_zoom_globals;

int32_t ow_view_zoom_4e11b0(int32_t index, int32_t delta,
                            const ow_view_zoom_globals *g,
                            const ow_render_ops *ops);

typedef struct {
    int32_t (*call_regs)(uint32_t va, ow_cb_args *args);
    int32_t (*call_eax_stack6)(uint32_t va, int32_t eax_val,
                               const int32_t vals[6]);
} ow_view_setup_4e1498_ops;

typedef struct {
    int32_t *max_index;    /* 0x12D7338 */
    const int32_t *disp_w; /* 0x52D284 */
    const int32_t *disp_h; /* 0x52D288 */
    uint8_t *views;        /* 0x12D6D6C, stride 0x94 */
    int32_t *slots;        /* 0x12D6CE0 */
    uint8_t **root_part;   /* 0x12D6CC4 */
    uint8_t **cam_parts;   /* 0x12D6CD0 */
} ow_view_setup_4e1498_globals;

int32_t ow_view_setup_4e1498(int32_t index, const int32_t args6[6],
                             const ow_view_setup_4e1498_globals *g,
                             const ow_view_setup_4e1498_ops *ops);

typedef struct {
    uint8_t **cam_parts;   /* 0x12D6CD0 */
    const int32_t *slots;  /* 0x12D6CE0 */
    const uint8_t *views;  /* 0x12D6D6C, stride 0x94 */
    int32_t *scale_mat;    /* 0x12D6C94 */
    int32_t *saved_pos;    /* 0x12D6CE8, 3 dwords/view */
    int32_t *saved_mat;    /* 0x12D6D00, 12 dwords/view */
} ow_view_transform_globals;

void ow_view_transform_4e1750(int32_t index,
                              const ow_view_transform_globals *g,
                              const ow_render_ops *ops);

/* mission.c: input_consume_key (0x4DD0DC). */
uint32_t ow_input_consume_key(uint32_t key, const int32_t *kb_active,
                              uint8_t *key_state);

/* mission.c: mission_menu_draw (0x46CC74). */
typedef struct {
    const int32_t *menu_active;   /* 0x7207F8 */
    uint8_t *const *menu_current; /* 0x720950 */
    const int32_t *menu_x;        /* 0x7207F0 */
    const int32_t *menu_y;        /* 0x7207F4 */
    const int32_t *menu_item_h;   /* 0x720954 */
    uint8_t *style;               /* 0x720808 */
    const char *dots6;            /* 0x5292AC (" \0.\0 \0") */
    const char *fmt_int;          /* 0x521FF4 ("%i") */
} ow_mission_menu_draw_globals;

typedef struct {
    int32_t (*call_regs)(uint32_t va, ow_cb_args *args);
    int32_t (*fmt_int)(char *buf, const char *fmt, int32_t val);
} ow_mission_menu_draw_ops;

void ow_mission_menu_draw(const ow_mission_menu_draw_globals *g,
                          const ow_mission_menu_draw_ops *ops);

/* mission.c: mission_menu_input (0x46CFF4). */
typedef struct {
    uint8_t *nav_flags;      /* 0x7207DC..0x7207E2 (7 bytes) */
    const uint8_t *keys;     /* 0x7207C8..0x7207D8 (17 bytes) */
    int32_t *fog_latch;      /* 0x528540 */
    uint8_t *const *fog_opt; /* 0x528EA8 */
    int32_t *fog_state;      /* 0x7207EC */
    int32_t *taunt_latches;  /* 0x528544..0x528568 (10 dwords) */
    int32_t *menu_active;    /* 0x7207F8 */
    uint8_t **menu_current;  /* 0x720950 */
    uint8_t *menu_hotkey;    /* 0x52901C (+4 is sel at 0x529020) */
    int32_t *menu_state_800; /* 0x720800 */
} ow_mission_menu_input_globals;

int32_t ow_mission_menu_input(const ow_mission_menu_input_globals *g,
                              const ow_sound_ops *ops);

/* mission.c: mission_menu_update (0x46C698). */
typedef struct {
    const uint8_t *nav_flags; /* 0x7207DC..0x7207E2 (7 bytes) */
    int32_t *menu_active;     /* 0x7207F8 */
    int32_t *esc_ready;       /* 0x7207FC */
    int32_t *menu_state_800;  /* 0x720800 */
    int32_t *nav_latch;       /* 0x720804 */
    uint8_t **menu_current;   /* 0x720950 */
    uint8_t *menu_main;       /* 0x52858C */
    int32_t *cd_was_playing;  /* 0x720958 */
    int32_t *menu_was_open;   /* 0x72095C */
    int32_t *menu_need_init;  /* 0x528588 */
    int32_t *cd_mode_out;     /* 0x52857C */
    int32_t *cd_track_saved;  /* 0x528580 */
    int32_t *cd_track_cur;    /* 0x528584 */
    uint32_t *audio_cb_slot;  /* 0x5285FC */
    uint8_t *audio_menu;      /* 0x720E40 (0x290 bytes) */
    const uint8_t *tpl_cd;    /* 0x526A2C (0x290 bytes) */
    const uint8_t *tpl_nocd;  /* 0x52679C (0x290 bytes) */
    const int32_t *music_mgr; /* 0xA045A4 */
    uint8_t *cd_obj_b8;       /* 0xA045B8 */
    uint8_t *cd_dev;          /* 0x135631C */
    const int32_t *sound_mgr; /* 0x135638C */
} ow_mission_menu_update_globals;

typedef struct {
    int32_t (*call_regs)(uint32_t va, ow_cb_args *args);
    void (*load_string)(uint32_t id, char *buf, int32_t size);
    void (*call_cb)(uint32_t fn, uint8_t *arg);
} ow_mission_menu_update_ops;

void ow_mission_menu_update(const ow_mission_menu_update_globals *g,
                            const ow_mission_menu_update_ops *ops);

/* mission.c: particles_draw (0x4320C0). */
void ow_particles_draw(int32_t render_ctx, const uint8_t *slots,
                       const ow_sound_ops *ops);

/* ---- Batch 174: World-FX dispatch/drawers, 3D health bars/beacon reticle,
 * and sky/geometry pass ---- */

/* mission.c: fx_draw_dispatch (0x4A9F34) and 7 World-FX sub-ticks. */
typedef struct {
    uint8_t *beams_pool;    /* 0xF86DA4 (0x28 slots, stride 0x2C) */
    uint8_t *flares_pool;   /* 0xF893CC (0x0F slots, stride 0x30) */
    uint8_t *streams_pool;  /* 0xF883AC (8 slots, stride 0x18) */
    uint8_t *ribbons_pool;  /* 0xF8846C (0x18 slots, stride 0x7C) */
    uint8_t *bolts_pool;    /* 0xF8991C (3 slots, stride 0xEC) */
    uint8_t *debris_pool;   /* 0xF85454 (90 slots, stride 0x44) */
} ow_fx_dispatch_globals;

int32_t ow_fx_draw_dispatch(int32_t ctx, int32_t unused_edx,
                            const ow_fx_dispatch_globals *g,
                            const ow_sound_ops *ops);
void ow_fx_beams_draw(int32_t ctx, int32_t unused_edx, uint8_t *pool,
                      int32_t count, const uint8_t *beam_tbl,
                      const ow_sound_ops *ops);
void ow_fx_flares_draw(int32_t ctx, int32_t unused_edx, uint8_t *pool,
                       int32_t count, const uint8_t *flare_tbl,
                       const ow_sound_ops *ops);
void ow_fx_stream_spawn(uint8_t *pool, int32_t count,
                        const ow_sound_ops *ops);
void ow_fx_ribbons_draw(int32_t ctx, int32_t unused_edx, uint8_t *pool,
                        int32_t count, const uint8_t *ribbon_tbl,
                        const ow_sound_ops *ops);
void ow_fx_lightning_draw(int32_t ctx, int32_t unused_edx, uint8_t *pool,
                          int32_t count, const uint8_t *bolt_tbl,
                          const ow_sound_ops *ops);
void ow_fx_trigger_lightning_draw(int32_t ctx, const int32_t *flag0,
                                  const int32_t *flag1, uint8_t *pool,
                                  const ow_sound_ops *ops);
void ow_fx_debris_sync(uint8_t *rec, const ow_sound_ops *ops);

/* mission.c: health bars (0x438D54), beacon reticle (0x4392F8),
 * point clip (0x4391C4), clip rect (0x4ADA44) and line clip (0x4AD9E0). */
typedef struct {
    const uint8_t *enabled; /* 0x527C48 */
    const uint8_t *slots;   /* 0x6574B8 (8 slots, stride 0x24) */
} ow_health_bars_globals;

void ow_health_bars_draw(int32_t view_idx, const ow_health_bars_globals *g,
                         const ow_sound_ops *ops);
int32_t ow_clip_point_to_rect(int32_t *pt, int32_t xmin, int32_t ymin,
                              int32_t xmax, int32_t ymax, int32_t cx,
                              int32_t cy);

typedef struct {
    const int32_t *pos;    /* 0x6575D8 (3 dwords) */
    const int32_t *active; /* 0x6575E4 */
} ow_beacon_reticle_globals;

void ow_beacon_reticle_draw(int32_t view_idx,
                            const ow_beacon_reticle_globals *g,
                            const ow_sound_ops *ops);

typedef struct {
    int16_t *w;  /* 0xF89C28 */
    int16_t *h;  /* 0xF89C2A */
    int32_t *cx; /* 0xF89C2C */
    int32_t *cy; /* 0xF89C30 */
    int16_t *x0; /* 0xF89C34 */
    int16_t *x1; /* 0xF89C36 */
    int16_t *y0; /* 0xF89C38 */
    int16_t *y1; /* 0xF89C3A */
} ow_clip_rect_globals;

void ow_clip_rect_set(int32_t x0, int32_t y0, int32_t x1, int32_t y1,
                      const ow_clip_rect_globals *g);
void ow_line_packet_draw_clipped(uint8_t *pkt, const ow_clip_rect_globals *g,
                                 const ow_sound_ops *ops);

/* render.c: poly_backface_cull (0x4D85C0) and sky_geometry_draw (0x4E427C). */
int32_t ow_poly_backface_cull(const uint8_t *const *poly_slot);

typedef struct {
    uint8_t *slots;          /* 0x12D7784 (4 slots, stride 0x2B0) */
    uint8_t *vpool;          /* 0x1291910 */
    float *max_z;            /* 0x1291D7C */
    float *far_z;            /* 0x1291D80 */
    const int32_t *d8c;      /* 0x1291D8C */
    float *min_z;            /* 0x1291D90 */
    int32_t *d98;            /* 0x1291D98 */
    int32_t *da4;            /* 0x1291DA4 */
    uint32_t *db0;           /* 0x1291DB0 */
    int32_t *db4;            /* 0x1291DB4 */
    uint32_t *dd4;           /* 0x1291DD4 */
    int32_t *dd8;            /* 0x1291DD8 */
    int32_t *ddc;            /* 0x1291DDC */
    int32_t *de0;            /* 0x1291DE0 */
    uint8_t *poly_out;       /* 0x1291DE4 */
    uint8_t **vpool_next;    /* 0x1291E38 */
    uint8_t *poly_in;        /* 0x1291E3C */
    uint16_t *tex_out;       /* 0x1291E90 */
    uint8_t **poly_in_ptr;   /* 0x52D1B0 */
    uint8_t **poly_out_ptr;  /* 0x52D1B4 */
    const float *z_clip_far; /* 0x52D1D8 */
    const float *far_const;  /* 0x52D414 */
    uint32_t *flags;         /* 0x13FAE24 */
    const uint8_t *tex_flags;/* 0x1288908 (stride 0x30) */
} ow_sky_geometry_globals;

void ow_sky_geometry_draw(uint8_t *ctx, const ow_sky_geometry_globals *g,
                          const ow_render_ops *ops);

/* ---- Batch 175: Full HUD inner + widgets + scoreboard closure (28 hooks) ---- */

/* angles.c: cos_4c5230 (0x4C5230) and fps_get_4cc524 (0x4CC524). */
int32_t ow_cos_4c5230(const int32_t *table, int32_t angle);
int32_t ow_fps_get_4cc524(const int32_t *fps);

/* mission.c: HUD helpers and text style/measure primitives. */
void ow_hud_help_close(uint8_t *help_flag_64af44, const ow_sound_ops *ops);
int32_t ow_hud_set_redraw_5299d0(int32_t val, int32_t *slot_5299d0);
uint8_t *ow_hud_icon_set_frames(uint8_t *icon, const uint8_t *frame_a,
                                const uint8_t *frame_b);
void ow_hud_damage_level_set(uint8_t *widget, int32_t value);
uint8_t *ow_text_set_fg_rgb(uint8_t *style, int32_t r, int32_t g, int32_t b);
uint8_t *ow_text_set_bg_rgb(uint8_t *style, int32_t r, int32_t g, int32_t b);
void ow_text_measure_4ed820(uint8_t *display, const char *text,
                            int32_t *out_w, int32_t *out_h,
                            const ow_font_height_ops *ops);
uint8_t *ow_text_style_ctor(uint8_t *style, const char *font_name,
                            ow_lstrcpy_a_fn lstrcpy_a);
typedef void (*ow_delete_object_fn)(uint32_t obj);
uint8_t *ow_text_style_dtor(uint8_t *style, ow_delete_object_fn del_obj);

/* mission.c: 2D line clip and HUD blip/line primitives. */
void ow_hud_line_draw_clipped(uint8_t *pkt, const ow_sound_ops *ops);
void ow_hud_blip_shape_draw(int32_t shape, int32_t x, int32_t y,
                            int32_t r, int32_t g, int32_t b,
                            int32_t size, int32_t jitter_mask,
                            const ow_sound_ops *ops);
int32_t ow_clip_line_2d(int32_t *x1, int32_t *y1, int32_t *x2, int32_t *y2,
                        int32_t min_x, int32_t min_y,
                        int32_t max_x, int32_t max_y);

/* mission.c: 7 HUD widgets + 2 vtable methods. */
void ow_hud_bitmap_draw(uint8_t *w, const ow_sound_ops *ops);
void ow_hud_weapon_icon_draw(uint8_t *w, const ow_sound_ops *ops);
void ow_hud_label_draw(uint8_t *w, const ow_sound_ops *ops);
void ow_hud_centered_label_draw(uint8_t *w, const ow_sound_ops *ops);
void ow_hud_damage_icon_draw(uint8_t *w, const ow_sound_ops *ops);
void ow_hud_bar_draw(uint8_t *w, const ow_sound_ops *ops);

typedef struct {
    int32_t (*call_regs)(uint32_t va, ow_cb_args *args);
    int32_t (*time_get_time)(void);
} ow_hud_target_brackets_ops;

void ow_hud_target_brackets_draw(uint8_t *obj,
                                 const ow_hud_target_brackets_ops *ops);
void ow_hud_unit_names_draw(uint8_t *obj, ow_lstrcpy_a_fn lstrcpy_a,
                            const ow_sound_ops *ops);
void ow_hud_radar_draw(uint8_t *radar, const ow_sound_ops *ops);

/* mission.c: scoreboard / help / objectives overlay screen (0x43B944). */
typedef struct {
    const char *str_na_full;     /* 0x521024 ("N/A") */
    const char *str_na_compact;  /* 0x521028 ("N/A") */
    const char *help_hdr[5][3];  /* 0x52102C..0x5210EE */
} ow_hud_overlay_screen_globals;

typedef struct {
    int32_t (*call_regs)(uint32_t va, ow_cb_args *args);
    void (*load_string)(uint32_t id, char *buf, int32_t size);
} ow_hud_overlay_screen_ops;

void ow_hud_overlay_screen_draw(uint8_t *sb,
                                const ow_hud_overlay_screen_globals *g,
                                const ow_hud_overlay_screen_ops *ops);

/* mission.c: 4 mission-active HUD inner targets. */
void ow_hud_finish_inner(uint8_t *hud, ow_hud_sub_draw_fn call_sub,
                         const ow_sound_ops *ops);
void ow_hud_draw_inner(uint8_t *hud, ow_hud_sub_draw_fn call_sub,
                       ow_lstrcpy_a_fn lstrcpy_a, const ow_sound_ops *ops);

typedef struct {
    int32_t *latch_hud;   /* 0x6575E8 (action 0x59) */
    int32_t *latch_radar; /* 0x6575EC (action 0x57) */
    int32_t *latch_sb;    /* 0x6575F0 (action 0x5C) */
    int32_t *latch_obj;   /* 0x6575F4 (action 0x5A) */
    int32_t *latch_help;  /* 0x6575F8 (action 0x0B) */
    int32_t *latch_close; /* 0x6575FC (action 0x62) */
} ow_hud_prepare_globals;

void ow_hud_prepare_inner(uint8_t *hud, const ow_hud_prepare_globals *g,
                          const ow_view_setup_4e1498_ops *ops);
void ow_hud_stat_update(uint8_t *hud, int32_t kind, int32_t val, int32_t sel,
                        ow_lstrcpy_a_fn lstrcpy_a, const ow_sound_ops *ops);

/* mission.c: batch 176 — audio loops, music state machine, QMixer wrappers,
 * CD/MCI/timer helpers, and Win32 mixer presets. */
typedef struct {
    uint32_t (*aux_get_num_devs)(void);
    uint32_t (*get_line_info)(uint32_t obj, void *mxl, uint32_t flags);
    uint32_t (*get_line_controls)(uint32_t obj, void *mxlc, uint32_t flags);
    uint32_t (*set_control_details)(uint32_t obj, void *mcd, uint32_t flags);
} ow_mixer_ops;

typedef struct {
    uint32_t *presets[4]; /* 0: 0x13FAF70, 1: 0x52D4B8, 2: 0x52D4F4, 3: 0x52D530 */
} ow_mixer_preset_tables;

void ow_mixer_set_cd_volume(uint8_t *mixer, uint32_t vol,
                            const int32_t *dev_count_13fafac,
                            uint32_t *preset2_52d4f4,
                            const ow_sound_ops *ops);
void ow_mixer_apply_preset(uint8_t *mixer, uint32_t preset,
                           const ow_mixer_preset_tables *t,
                           const ow_mixer_ops *mops,
                           const ow_sound_ops *ops);
void ow_mixer_set_line_volume(uint8_t *mixer, uint32_t comp_type, uint32_t vol,
                              const char *str_cd_524cdb,
                              const ow_mixer_ops *mops,
                              const ow_sound_ops *ops);

int32_t ow_cd_set_play_range(uint8_t *cd_obj, uint32_t from, uint32_t to);
uint32_t ow_cd_status_pos(const uint8_t *cd_obj, uint32_t *out_pos,
                          const ow_cd_audio_ops *ops);
uint32_t ow_cd_status_mode(const uint8_t *cd_obj, uint32_t *out_mode,
                           const ow_cd_audio_ops *ops);
int32_t ow_cd_music_play(uint8_t *cd_obj, uint32_t from, uint32_t to,
                         const ow_sound_ops *ops);
int32_t ow_cd_music_pause(uint8_t *cd_obj, const ow_sound_ops *ops);
int32_t ow_cd_music_pos(uint8_t *cd_obj, uint32_t *out_pos,
                        const ow_sound_ops *ops);
int32_t ow_time_mark_us(const ow_time_globals *g, uint32_t *baseline_us,
                        const ow_time_ops *ops);

void ow_qmix_music_play(const int32_t *waves, int32_t slot, int32_t vol,
                        int32_t pos, const ow_qmixer_globals *g,
                        const ow_qmixer_ops *ops, const ow_sound_ops *vops);
int32_t ow_qmix_music_get_pos(const ow_qmixer_globals *g,
                              const ow_qmixer_ops *ops,
                              const ow_sound_ops *vops);
void ow_qmix_channel_set_vol(int32_t vol, const ow_qmixer_globals *g,
                             const ow_qmixer_ops *ops,
                             const ow_sound_ops *vops);
void ow_qmix_channel_stop(uint8_t flush, const ow_qmixer_globals *g,
                          const ow_qmixer_ops *ops, const ow_sound_ops *vops);
void ow_qmix_ambient_play(const int32_t *waves, int32_t slot, int32_t vol,
                          const ow_qmixer_globals *g,
                          const ow_qmixer_ops *ops, const ow_sound_ops *vops);

uint8_t *ow_entity_slot_426958(int32_t idx, uint8_t *table_647920);
void ow_sound_closest2_vec3(const int32_t *pts, int32_t count,
                            int32_t *out_idx, int32_t *out_dist,
                            const int32_t *listener_f8c2b8,
                            const ow_sound_ops *ops);

typedef struct {
    const int32_t *pts_52bd98;
    const int32_t *radius_52cb34;
    const uint8_t *underwater_f8c2d1;
    uint8_t *snd_req_fa265c; /* +0 id, +4 key, +0xC vol, +0x28 ptr, +0xD4 pos */
    const int32_t *snd_dev_135638c;
} ow_sound_mission7_globals;

void ow_sound_mission7_emitter(int32_t this_obj,
                               const ow_sound_mission7_globals *g,
                               const ow_sound_ops *ops);

void ow_music_cue_set(uint8_t *cue, uint8_t *hdr, uint8_t vol,
                      const uint32_t s[12]);

typedef struct {
    uint8_t *audio_base;         /* 0xF89C3C (0x26A0 bytes through 0xF8C2DB) */
    uint8_t *dgroup_52bbe0;      /* 0x52BBE0 (0x029C bytes through 0x52BE7B) */
    const int32_t *dist_52c6e4;  /* 0x52C6E4 */
    uint8_t *snd_req_fa265c;     /* 0xFA265C (0xE0 bytes through 0xFA273B) */
    const int32_t *snd_dev;      /* 0x135638C */
    const int32_t *sfx_vol_min;  /* 0x13FAFCC */
    const int32_t *sfx_vol_max;  /* 0x13FAFD0 */
    int32_t *sfx_vol_cur;        /* 0x13FAFDC */
    uint32_t cd_obj_va;          /* 0x135631C */
    uint32_t mixer_obj_va;       /* 0xA045AC */
    uint32_t cd_music_obj_va;    /* 0xA045B8 */
} ow_audio_state;

uint8_t ow_music_combat_check(const ow_audio_state *s);
void ow_cd_track_play_segment(const ow_audio_state *s,
                              const ow_sound_ops *ops);
void ow_music_track_switch(int8_t slot, const ow_audio_state *s,
                           const ow_sound_ops *ops);
void ow_music_state_transition(int8_t target, const ow_audio_state *s,
                               const ow_sound_ops *ops);
void ow_music_mission_tick(int32_t this_obj, const ow_audio_state *s,
                           const ow_sound_ops *ops);
void ow_ambient_sound_tick(const ow_audio_state *s, const ow_sound_ops *ops);
void ow_sound_event_loop(int32_t this_obj, const ow_audio_state *s,
                         const ow_sound_ops *ops);

/* angles.c: batch 177 — float frame-delta getters (0x4CC52C, 0x4CC534). */
float ow_frame_dt_sec(const float *dt_sec_f8ffe8);
float ow_frame_dt_scaled_sec(const float *dt_scaled_f8ffec);

/* mission.c: batch 177 — 35 SP sub-ticks beneath 0x433F70 (tiny leaves,
 * powerup/overlay/door/patrol clusters, camera subsystem, and scripted
 * structure demolition / mesh shatter FX). */
void ow_camera_set_look_target(const int32_t *pos, int32_t idx,
                               uint8_t *const *views_12d6cc8);
void ow_sound_set_player_pos(const int32_t *pos, int32_t *dst_f8c2c4);
int32_t ow_player_health_pct(const uint8_t *player);
void ow_sound_set_player_hp(int32_t hp, int32_t *hp_f8c1ec);
void ow_sound_set_underwater(uint8_t flag, uint8_t *flag_f8c2d1);

typedef struct {
    uint8_t *splash_f8c2d0;
    const int32_t *player_pos_f8c2c4;
    uint8_t *snd_req_fa265c;
    const int32_t *snd_dev_135638c;
} ow_splash_globals;

void ow_sound_set_splash_state(uint8_t active, const ow_splash_globals *g,
                               const ow_sound_ops *ops);

typedef struct {
    int32_t *timer_f852bc;
    uint8_t *state_f852b8;
    int32_t *voice_id_52bbcc;
} ow_voice_timer_globals;

void ow_mission_voice_timer_tick(const ow_voice_timer_globals *g,
                                 const ow_sound_ops *ops);

typedef struct {
    int32_t *pos_7205f8;
    const int32_t *slot_720630;
    uint8_t *buf_71f3e0;
} ow_net_event4_globals;

void ow_net_queue_event4(uint8_t type, uint8_t param,
                         const ow_net_event4_globals *g,
                         const ow_sound_ops *ops);

typedef struct {
    const uint8_t *enabled_7210d2;
    const int16_t *count_7210d0;
    int16_t *timer_7210d4;
    uint8_t *slots_7211e8; /* stride 0x94 (148) */
} ow_powerup_respawn_globals;

void ow_powerup_respawn_tick(int32_t dt, const ow_powerup_respawn_globals *g,
                             const ow_sound_ops *ops);

void *ow_unit_slot_436740(int32_t idx, const int32_t *count_64b5e8,
                          void *const *table_64b1dc);

typedef struct {
    const uint8_t *enabled_527c48;
    uint8_t *slots_6574b8; /* 8 slots, stride 0x24 */
} ow_target_overlay_globals;

void ow_target_overlay_tick(const ow_target_overlay_globals *g,
                            const ow_sound_ops *ops);

void ow_sound_stop_current(const int32_t *snd_dev_135638c,
                           const int32_t *snd_req_id_fa265c,
                           const ow_sound_ops *ops);
void *ow_sound_door_pos_get(int32_t idx, uint8_t *table_f89c88);
void *ow_sound_special_door_pos(void *pos_f89df0);

typedef struct {
    uint8_t *doors_647754; /* 20 slots, stride 0x14 */
    const uint32_t *sound_obj_a045a4;
    uint8_t *snd_req_fa265c;
} ow_door_anim_globals;

void ow_door_anim_tick(const ow_door_anim_globals *g,
                       const ow_sound_ops *ops);

void ow_vec3_look_angles(int16_t *out, const int32_t *from, const int32_t *to,
                         const ow_sound_ops *ops);
uint8_t ow_sound_emitter_set_pos(int8_t slot, const int32_t *pos,
                                 uint8_t *emitters_f8bb54);

typedef struct {
    const int32_t *ent_idx_648850;
    uint8_t *entities_647920;  /* stride 44 */
    const int32_t *wps_648854; /* 4 vec3s */
    float *t_648884;
    int32_t *prev_648888;
    int32_t *next_64888c;
    uint8_t *const *node_648890;
    const uint32_t *sound_obj_a045a4;
} ow_patrol_mover_globals;

typedef float (*ow_ret_f32_cb)(void);

void ow_patrol_mover_tick(const ow_patrol_mover_globals *g,
                          ow_ret_f32_cb get_dt_scaled,
                          const ow_sound_ops *ops);

int32_t ow_angle_approach_i16(int32_t cur, int32_t tgt, int32_t rate,
                              const ow_sound_ops *ops);
int32_t ow_world_raycast(int32_t a0, int32_t a1, int32_t a2, int32_t a3,
                         int32_t st0, int32_t st1, uint32_t *flag_f8d390,
                         const ow_sound_ops *ops);
void ow_view_set_angles(const void *ang, int32_t idx,
                        uint8_t *const *views_12d6cd0);
void ow_view_set_pos(const void *pos, int32_t idx,
                     uint8_t *const *views_12d6cd0);

typedef struct {
    int32_t *tmp_in_f853c8;  /* 3 i32s: 0xF853C8..D0 */
    int16_t *tmp_ang_f853d4; /* 3 i16s: 0xF853D4..D8 */
    int32_t *tmp_out_f853dc; /* 3 i32s: 0xF853DC..E4 */
    int32_t *mat_f853e8;     /* 9 i32s: 0xF853E8..5408 */
    int32_t *prev_pos_f85418;/* 3 i32s: 0xF85418..20 */
} ow_camera_globals;

void ow_camera_wall_clip(uint8_t *player, const ow_camera_globals *g,
                         const ow_sound_ops *ops);
void ow_camera_tick(uint8_t *player, const ow_camera_globals *g,
                    const ow_sound_ops *ops);

int32_t *ow_vec3_jitter_rand(const int32_t *base, int32_t rx, int32_t ry,
                             int32_t rz, int32_t *out_647910,
                             const ow_sound_ops *ops);
void *ow_particle_spawn_vel(const int32_t *pos, const int32_t *vel,
                            int32_t scale, int8_t kind,
                            const ow_sound_ops *ops);
void ow_collapse_marker_trigger(const int32_t *pos,
                                uint8_t *const *marker_64ac2c,
                                const ow_sound_ops *ops);
void ow_world_switch_set_state(uint16_t id, uint16_t state,
                               uint8_t *const *switches_f8528c,
                               const ow_sound_ops *ops);
void ow_anim_node_set_frame(uint8_t *node, uint32_t frame,
                            const ow_sound_ops *ops);

typedef struct {
    int32_t *tri_count_12d6a1c;
    int32_t *batch_count_12d6a20;
    int32_t *aux_count_12d6a24;
    int32_t *flag_a_12d6a4c;
    int32_t *flag_b_12d6a50;
    const int32_t *xform_ctx_12d6a54;
    int32_t *scale_cur_52d210;
    const int32_t *scale_src_52d214;
    uint32_t parts_buf_va;  /* 0x12BA6D8 */
    uint32_t mats_buf_va;   /* 0x12C23D8 */
    uint32_t scratch_va;    /* 0x12C6ED8 */
} ow_shatter_collect_globals;

void ow_shatter_collect_tris(uint8_t *node,
                             const ow_shatter_collect_globals *g,
                             const ow_sound_ops *ops);

typedef struct {
    uint8_t *const *root_12d7780;
    uint8_t *const *ctx_12d777c;
    uint8_t *slots_12d7784;    /* 4 slots, stride 0x2B0 */
    uint8_t **cur_slot_12d8244;
} ow_shatter_spawn_globals;

void ow_shatter_spawn(uint8_t *node, const int32_t *pos, int32_t base_vz,
                      int32_t ttl, const ow_shatter_spawn_globals *g,
                      const ow_sound_ops *ops);
void ow_shatter_record_parts(const uint8_t *entries, int32_t count,
                             const uint8_t *mats, uint8_t *const *slot_12d8244,
                             const ow_sound_ops *ops);

typedef struct {
    uint8_t *state_648294; /* 0x648294..0x64839B (0x108 bytes) */
    int32_t *vel_6478ec;   /* 0x6478EC..0x647903 (6 i32s: tower & struct vel) */
    uint8_t *snd_req_fa265c;
} ow_demolition_globals;

void ow_blow_tower_tick(const ow_demolition_globals *g,
                        const ow_sound_ops *ops);
void ow_structure_collapse_reset(int32_t part_id, void *node,
                                 const ow_demolition_globals *g);
void ow_structure_collapse_tick(const ow_demolition_globals *g,
                                const ow_sound_ops *ops);

/* mission.c: batch 178 — 0x411E78 Units/AI tick and 20 sub-routines. */
typedef struct {
    int32_t (*call_regs)(uint32_t va, ow_cb_args *args);
    uint8_t (*vcall04)(void *actor);
    void (*vcall08)(void *actor, int32_t a1, int32_t dmg, int32_t hit_type,
                    void *dir);
    void (*vcall14)(void *actor, int32_t squad_idx, int32_t rank);
    void (*vcall28)(void *actor, int32_t dt);
} ow_units_ops;

typedef struct {
    int32_t *unit_count_530010;    /* 0x530010 */
    uint8_t *squads_530014;        /* 0x530014, stride 0xE8 */
    uint8_t **vis_nodes_533a14;    /* 0x533A14, 48 ptrs */
    uint8_t *vis_owners_533ad4;    /* 0x533AD4, 48 bytes (i8) */
} ow_units_globals;

typedef struct {
    uint32_t *trig_count_a026ec;   /* 0xA026EC */
    uint8_t *trigs_a026f0;         /* 0xA026F0, stride 0x14 */
    uint32_t *act_count_a02ad8;    /* 0xA02AD8 */
    uint8_t *acts_a02adc;          /* 0xA02ADC, stride 0x18 */
} ow_trigger_fire_globals;

int32_t ow_unit_count_get(const int32_t *count_530010);
void ow_squad_waypoint_tick(uint8_t *squad, const ow_units_ops *ops);
void ow_squad_abstract_combat(uint8_t *squad, const ow_units_globals *g,
                              const ow_units_ops *ops);
void ow_squad_unmaterialized_order_tick(uint8_t *squad, int32_t dt,
                                        const ow_units_globals *g,
                                        const ow_units_ops *ops);
void ow_units_update_tick(const int32_t *focus_pts, int32_t focus_cnt,
                          const ow_units_globals *g, const ow_units_ops *ops);
void ow_squad_materialize(int32_t squad_idx, const ow_units_globals *g,
                          const ow_units_ops *ops);
void ow_squad_abstract_move(uint8_t *squad, const int32_t *dst, int32_t dt);
void ow_units_lod_materialize(const int32_t *focus_pts, int32_t focus_cnt,
                              int32_t dt, const ow_units_globals *g,
                              const ow_units_ops *ops);
void ow_squad_acquire_target(uint8_t *squad, const ow_units_globals *g,
                             const ow_units_ops *ops);
int32_t *ow_formation_offset_local(int32_t form, int32_t rank, int32_t spacing,
                                   int32_t *out, const int32_t *tab6_527b80,
                                   const int32_t *tab7_527bc8);
int32_t *ow_formation_offset_world(int8_t form, int32_t rank, int32_t spacing,
                                   int32_t *out, const int32_t *mat,
                                   const ow_units_ops *ops);
int32_t ow_actor_list_count(const int32_t *count_64b5e8);
void *ow_actor_list_base(void *base_64b1dc);
int32_t ow_live_unit_attach_visual(int32_t idx, uint8_t *vis,
                                   uint8_t *const *live_71b878,
                                   const ow_units_ops *ops);
uint8_t ow_live_unit_arrived(int32_t idx, const int32_t *nav, int32_t rad,
                             const int32_t *count_71bc60,
                             uint8_t *const *live_71b878,
                             const ow_units_ops *ops);
void ow_actor_bind_node(uint8_t *actor, void *node);
void ow_actor_set_pos(uint8_t *actor, const int32_t *pos);
void ow_actor_set_angles(uint8_t *actor, const int16_t *ang);
void *ow_nav_point_get(int32_t idx, uint8_t *nav_a01ac0);
void ow_trigger_event_fire(const uint8_t *ev, const ow_trigger_fire_globals *g,
                           const ow_units_ops *ops);
int32_t ow_mission_unit_find(int32_t mis_id, int32_t *out_is_player,
                             const int16_t *player_id_a026d2,
                             const ow_units_ops *ops);

/* mission.c: batch 179 — 0x4A9888 Projectile & Env Pool Tick (29 hooks). */
typedef struct {
    int32_t (*call_regs)(uint32_t va, ow_cb_args *args);
    float (*frame_dt_scaled_sec)(void);
    uint8_t (*vcall04)(void *actor);
    void (*vcall08)(void *actor, int32_t a1, int32_t dmg, int32_t hit_type,
                    void *dir);
    void (*vcall0C)(void *actor, int32_t owner_idx, int32_t proj_type);
} ow_proj_ops;

typedef struct {
    uint8_t *projs_f85454;          /* 0xF85454, 90 slots, stride 0x44 */
    void **lights_f87484;           /* 0xF87484, 90 light handles */
    uint8_t *homing_f87e0c;         /* 0xF87E0C, 24 slots, stride 0x3C */
    uint8_t *trails_f8846c;         /* 0xF8846C, 24 slots, stride 0x7C */
    uint8_t *ballistic_f8900c;      /* 0xF8900C, 48 slots, stride 0x14 */
    uint8_t *swarm_f8969c;          /* 0xF8969C, 20 slots, stride 0x20 */
    uint8_t *lightning_f8991c;      /* 0xF8991C, 3 slots, stride 0xEC */
    uint8_t *ray_hit_f85424;        /* 0xF85424, 0x30-byte ray result */
    uint8_t *beam_f8c008;           /* 0xF8C008: i32 dist, i32[3] pos, u8 flag */
    uint8_t *snd_req_fa265c;        /* 0xFA265C (+0xD4 = 0xFA2730 pos buf) */
    const uint32_t *sound_obj_a045a4; /* 0xA045A4 */
    uint8_t *burns_64a60c;          /* 0x64A60C, 16 slots, stride 0x20 */
    const int32_t *destr_count_64791c; /* 0x64791C */
    uint8_t *destr_647920;          /* 0x647920, stride 0x2C */
    void *const *world_656b48;      /* 0x656B48 */
    uint8_t *ground_657258;         /* 0x657258..0x65739F (0x148 bytes) */
    const uint8_t *voxel_12d6c44;   /* 0x12D6C44..0x12D6C73 (0x30 bytes) */
    int32_t *col_mode_1353054;      /* 0x1353054 */
    void **col_mat_1353058;         /* 0x1353058 */
    uint8_t *col_block_1353698;     /* 0x1353698..0x13538DF (0x248 bytes) */
    const uint8_t *voxel_shift_52d2b8; /* 0x52D2B8 */
} ow_proj_globals;

uint8_t ow_proj_env_pool_tick(float dt_frames, const ow_proj_globals *g,
                              const ow_proj_ops *ops);
void ow_trail_ribbon_tick(uint8_t *pool, int32_t cnt, int8_t dt);
void ow_homing_mover_tick(uint8_t *pool, int32_t cnt, int32_t grav,
                          const ow_proj_ops *ops);
void ow_homing_steer_angles(uint8_t *slot, float dt, const ow_proj_ops *ops);
void ow_ballistic_mover_tick(uint8_t *pool, int32_t cnt, int32_t grav,
                             const ow_proj_ops *ops);
void ow_swarm_mover_tick(uint8_t *pool, int32_t cnt, const ow_proj_ops *ops);
int32_t ow_burn_pool_tick(float dt, const ow_proj_globals *g,
                          const ow_proj_ops *ops);
void ow_burn_slot_step(uint8_t *slot, float dt, const ow_proj_ops *ops);
void ow_proj_linear_step(uint8_t *proj, float dt_sec, int32_t gravity);
void ow_proj_free(uint8_t *proj, const ow_proj_globals *g,
                  const ow_proj_ops *ops);
int32_t ow_proj_loop_sound_id(uint32_t type);
void ow_ballistic_slot_free(uint8_t *proj);
void ow_homing_slot_free(uint8_t *proj);
void ow_swarm_slot_free(uint8_t *proj);
int32_t ow_proj_collide_step(uint8_t *proj, const ow_proj_globals *g,
                             const ow_proj_ops *ops);
int32_t ow_actor_segment_hit(uint8_t *const *actors, int32_t cnt,
                             const int32_t *p0, const int32_t *p1,
                             int32_t seg_len, int32_t rad,
                             const ow_proj_ops *ops);
void *ow_ground_height_query(const int32_t *pos, const ow_proj_globals *g,
                             const ow_proj_ops *ops);
int32_t ow_terrain_height_at(uint8_t *q, const int32_t *pos,
                             void *const *world_656b48,
                             const ow_proj_ops *ops);
void ow_collide_push_vec(int32_t *out, const uint8_t *hits, int16_t idx);
void ow_part_collide_world(uint8_t *part, uint8_t *hits, int32_t test_terrain,
                           void *extra, void *arg4, const ow_proj_globals *g,
                           const ow_proj_ops *ops);
int32_t ow_voxel_grid_cell_empty(int32_t x, int32_t y, int32_t z,
                                 const uint8_t *voxel_12d6c44);
void ow_vec3_normalize_q12(const int32_t *in, int32_t *out);
int32_t ow_proj_world_ray_hit(uint8_t *proj, int32_t *oid, int32_t *sid,
                              uint8_t *ray_hit_f85424, const ow_proj_ops *ops);
void ow_world_ray_segment(const int32_t *p0, const int32_t *p1, int32_t steps,
                          uint8_t *out, uint8_t *col_block_1353698,
                          const ow_proj_ops *ops);
void ow_world_cell_ray(uint8_t *part, uint8_t *out, int32_t rad,
                       const ow_proj_globals *g, const ow_proj_ops *ops);
void *ow_ballistic_ground_test(const int32_t *pos, int32_t up_tiles,
                               int32_t down_tiles, const ow_proj_globals *g,
                               const ow_proj_ops *ops);
uint8_t ow_proj_detonate(int16_t slot_idx, const ow_proj_globals *g,
                         const ow_proj_ops *ops);
void *ow_explosion_particle_spawn(const int32_t *pos, int32_t scale,
                                  int8_t kind, int32_t flash,
                                  const ow_proj_ops *ops);
void ow_destructible_splash_loop(const int32_t *pos, int32_t rad, int16_t dmg,
                                 const ow_proj_globals *g,
                                 const ow_proj_ops *ops);

/* batch 180: player helpers, HUD nav/auto-target, physics collision & kbd readers (35 hooks) */
typedef struct {
    int32_t (*call_regs)(uint32_t addr, ow_cb_args *a);
    float (*frame_dt_sec)(void);
    uint8_t (*vcall04)(void *actor);
    void (*vcall08)(void *actor, int32_t a1, int32_t dmg, int32_t hit_type,
                    void *dir);
} ow_player_ops;

typedef struct {
    const char *msg_oob_kill_747e7c;    /* 0x747E7C */
    const char *msg_oob_warn_747ffc;    /* 0x747FFC */
    const char *msg_oob_clear_747efc;   /* 0x747EFC */
    const int16_t *pickup_cnt_7210d0;   /* 0x7210D0 */
    uint8_t *pickups_721158;            /* 0x721158 (+0x91 = 0x7211E9) */
    const uint8_t *area_cnt_a026a1;     /* 0xA026A1 */
    const uint8_t *area_idx_a026a2;     /* 0xA026A2 */
    uint8_t *area_done_a026ba;          /* 0xA026BA */
    const uint8_t *nav_a01ac0;          /* 0xA01AC0 */
    const int16_t *player_mis_a026d2;   /* 0xA026D2 */
    const uint32_t *trig_cnt_a026ec;    /* 0xA026EC */
    uint8_t *trigs_a026f0;              /* 0xA026F0 */
    const uint32_t *act_cnt_a02ad8;     /* 0xA02AD8 */
    const uint8_t *acts_a02adc;         /* 0xA02ADC */
    int32_t *aim_origin_6575d8;         /* 0x6575D8..0x6575E7 (pos[3], valid) */
    uint8_t *const *actors_64b1dc;      /* 0x64B1DC */
    const int32_t *actor_cnt_64b5e8;    /* 0x64B5E8 */
    uint8_t *reticle_f89be8;            /* 0xF89BE8 */
    uint8_t *target_box_657130;         /* 0x657130..0x657163 */
    const uint8_t *burns_64a60c;        /* 0x64A60C */
    uint8_t *hud_flag_656dac;           /* 0x656DAC */
    uint8_t *input_hist_fa273c;         /* 0xFA273C */
    uint8_t *kbd_scratch_648898;        /* 0x648898..0x6488F7 (0x60 bytes) */
    void *str_handle_12b20f8;           /* 0x12B20F8 */
    const uint32_t *sound_obj_a045a4;   /* 0xA045A4 */
    uint8_t *snd_req_fa265c;            /* 0xFA265C (+0xD4 = 0xFA2730) */
    const int32_t *switch_pos_f8c2b8;   /* 0xF8C2B8 */
    const int32_t *debris_vel_527b74;   /* 0x527B74 ({0, 0, 32}) */
    uint8_t *const *world_root_12d7368; /* 0x12D7368 */
    int32_t *wpq_sp_12d736c;            /* 0x12D736C */
    uint8_t *const *wpq_stack_52d28c;   /* 0x52D28C */
    const int32_t *wpq_scale_52d218;    /* 0x52D218 */
    int32_t *fidget_idx_643260;         /* 0x643260 */
} ow_player_globals;

void ow_player_world_bounds_check(uint8_t *player, const ow_player_globals *g,
                                  const ow_player_ops *ops);
void *ow_pickup_find_near(const int32_t *pos, int32_t radius,
                          const ow_player_globals *g,
                          const ow_player_ops *ops);
uint8_t ow_trigger_player_area_tick(const int32_t *pos,
                                    const ow_player_globals *g,
                                    const ow_player_ops *ops);
void ow_player_hud_nav_markers(uint8_t *player, const ow_player_ops *ops);
void ow_player_hud_trail_push(uint8_t *hud, int32_t val);
void *ow_hud_marker_init(uint8_t *m);
int32_t ow_hud_marker_add(uint8_t *hud, uint8_t *m, const ow_player_ops *ops);
void ow_hud_compass_marker_push(uint8_t *c, const uint8_t *m);
void ow_player_aim_origin_set(const int32_t *pos, int32_t *aim_origin_6575d8);
uint8_t ow_auto_target_scan(const int32_t *mat, const int32_t *orig,
                            uint8_t *slot, float scale,
                            const ow_player_globals *g,
                            const ow_player_ops *ops);
void ow_target_slot_clear(uint8_t *slot);
void ow_target_validate(uint8_t *slot, const int32_t *orig, float scale,
                        const ow_player_ops *ops);
void ow_reticle_state_set(int32_t idx, uint8_t locked, uint8_t *reticle_f89be8);
void ow_target_box_update(const char *name, int16_t dx, int16_t bx, int32_t ecx,
                          uint8_t *target_box_657130);
void ow_target_box_clear(uint8_t *target_box_657130);
void ow_weapon_cooldown_tick(uint8_t *w, int32_t dt);
void ow_hud_ammo_format(uint8_t *hud, int16_t slot, int16_t val);
void ow_hud_player_pos_update(uint8_t *hud, int32_t x, int32_t y, int32_t z,
                              const ow_player_ops *ops);
int32_t ow_burn_zone_check(const int32_t *pos, const uint8_t *burns_64a60c,
                           const ow_player_ops *ops);
uint8_t ow_hud_flag_get(const uint8_t *hud_flag_656dac);
void ow_hud_flag_set(uint8_t v, uint8_t *hud_flag_656dac);
uint8_t ow_input_action_read(int32_t act, int32_t slot, int32_t dev,
                             uint8_t *input_hist_fa273c,
                             const ow_player_ops *ops);
uint8_t ow_input_dev_any_pressed(int32_t dev, const ow_player_ops *ops);
uint8_t ow_input_any_move_pressed(const ow_player_ops *ops);
void ow_kbd_turn_read(uint8_t *p, uint8_t *kbd_scratch_648898,
                      const ow_player_ops *ops);
void ow_kbd_walk_read(uint8_t *p, uint8_t *kbd_scratch_648898,
                      const ow_player_ops *ops);
void ow_kbd_pitch_read(uint8_t *p, uint8_t *kbd_scratch_648898);
void ow_kbd_airborne_read(uint8_t *p, uint8_t *kbd_scratch_648898,
                          const ow_player_ops *ops);
void ow_player_angles_integrate(uint8_t *p, const ow_player_ops *ops);
void ow_player_pos_integrate(uint8_t *p, uint8_t *kbd_scratch_648898,
                             const ow_player_ops *ops);
void ow_player_physics_collide(uint8_t *p, const ow_player_globals *g,
                               const ow_player_ops *ops);
void ow_world_point_query(const int32_t *pos, uint8_t *out,
                          const ow_player_globals *g,
                          const ow_player_ops *ops);
int32_t ow_world_query_scale_get(const int32_t *wpq_scale_52d218);
void ow_player_slide_response(const uint8_t *p, const int32_t *nrm,
                              int16_t *out, const ow_player_ops *ops);
void ow_player_anim_posture_step(uint8_t *p, const ow_player_globals *g,
                                 const ow_player_ops *ops);

/* batch 181: Phase 2 closing batch — 0x41EFD4 action_cheat_dispatch,
 * 0x452244 unit_stats_init_by_type, and the 4 top-level gameplay/player
 * tick orchestrators (0x433F70, 0x47117C, 0x46E974, 0x428980). */
typedef struct {
    int32_t (*call_regs)(uint32_t addr, ow_cb_args *a);
    float (*frame_dt_sec)(void);
    void (*vcall08)(void *actor, int32_t a1, int32_t dmg, int32_t hit_type,
                    void *dir);
    uint32_t (*time_get_ms)(void);
} ow_close181_ops;

typedef struct {
    /* 0x41EFD4 action_cheat_dispatch */
    const int32_t *action_gate_527b34;  /* 0x527B34 */
    int32_t *cheat_flags_647418;        /* 0x647418 (66 dwords: F[0..65]) */
    int32_t *saved_sig_647520;          /* 0x647520 */
    uint8_t **players_ptr_647524;       /* 0x647524 */
    const int32_t *lobby_open_71f278;   /* 0x71F278 */
    void *net_mgr_71bed4;               /* 0x71BED4 */
    void *str_handle_12b20f8;           /* 0x12B20F8 */
    const char *str_gizmo_on_520a00;    /* 0x520A00 */
    const char *str_lynden_on_520a1f;   /* 0x520A1F */
    const char *str_jon_on_520a4d;      /* 0x520A4D */
    const char *str_gizmo_off_520a79;   /* 0x520A79 */
    const char *str_lynden_off_520a98;  /* 0x520A98 */
    const char *str_jon_off_520ac6;     /* 0x520AC6 */
    /* 0x433F70 mission_sim_tick */
    uint8_t *cam_latch_527c3c;          /* 0x527C3C */
    int32_t *hud_latch_527c38;          /* 0x527C38 */
    uint8_t *hud_vis_64b1d8;            /* 0x64B1D8 */
    uint16_t *glider_latch_527c34;      /* 0x527C34 */
    int32_t *cheat31_latch_527c40;      /* 0x527C40 */
    int32_t *cam_idx_64af3c;            /* 0x64AF3C */
    int32_t *cam_mode_64af40;           /* 0x64AF40 */
    const int32_t *mp_timer_on_64b5f8;  /* 0x64B5F8 */
    int32_t *mp_timer_val_64b5f4;       /* 0x64B5F4 */
    int32_t *mp_done_656d4c;            /* 0x656D4C (8 dwords) */
    int32_t *mp_score_656d6c;           /* 0x656D6C (8 dwords) */
    const uint32_t *sound_obj_a045a4;   /* 0xA045A4 */
    const char *wav_520d44;             /* 0x520D44 */
    const char *wav_520d60;             /* 0x520D60 */
    const char *wav_520d7c;             /* 0x520D7C */
    const char *wav_520d98;             /* 0x520D98 */
    const char *wav_520db4;             /* 0x520DB4 */
    const char *wav_520dd0;             /* 0x520DD0 */
    const char *wav_520dec;             /* 0x520DEC */
    const char *wav_520e08;             /* 0x520E08 */
    const char *wav_520e24;             /* 0x520E24 */
    const char *wav_520e40;             /* 0x520E40 */
    const char *wav_520e5c;             /* 0x520E5C */
    const char *wav_520e78;             /* 0x520E78 */
    const char *wav_520e94;             /* 0x520E94 */
    /* 0x47117C player_sim_tick & 0x46E974 player_local_actions_tick */
    uint8_t *players_72365c;            /* 0x72365C (8 x 0x48E4) */
    uint8_t *death_flag_723658;         /* 0x723658 */
    uint8_t *fall_snd_723659;           /* 0x723659 */
    uint32_t *respawn_t0_748500;        /* 0x748500 */
    uint32_t *respawn_now_748504;       /* 0x748504 */
    uint32_t *respawn_dt_7484fc;        /* 0x7484FC */
    int32_t *sig_scale_748508;          /* 0x748508 */
    int32_t *saved_suit_748510;         /* 0x748510 */
    int32_t *order_ack_748514;          /* 0x748514 */
    const int32_t *order_sel_748518;    /* 0x748518 */
    int32_t *order_latch_5292c0;        /* 0x5292C0 */
    const char *msg_full_747f7c;        /* 0x747F7C */
    const char *msg_shield_747dfc;      /* 0x747DFC */
    const char *msg_cloak_747d7c;       /* 0x747D7C */
    uint8_t *snd_req_fa265c;            /* 0xFA265C (+0xD4 = 0xFA2730) */
    const uint32_t *voice_obj_135638c;  /* 0x135638C */
    const double *dbl_50_522074;        /* 0x522074 (50.0) */
    const double *dbl_001_52207c;       /* 0x52207C (0.01) */
    const double *dbl_095_522084;       /* 0x522084 (0.95) */
    /* 0x428980 player_body_control_tick */
    int32_t *hud_toggle_latch_527b40;   /* 0x527B40 */
    int32_t *light_latch_527b38;        /* 0x527B38 */
    int32_t *sex_latch_527b3c;          /* 0x527B3C */
    const char *str_sex_520c20;         /* 0x520C20 */
    uint8_t *kbd_scratch_648898;        /* 0x648898..0x6488DF */
    /* 0x452244 unit_stats_init_by_type */
    uint8_t *const *live_units_71b878;  /* 0x71B878 */
} ow_close181_globals;

int32_t ow_action_cheat_dispatch(int32_t action_id,
                                 const ow_close181_globals *g,
                                 const ow_close181_ops *ops);
void ow_player_body_control_tick(uint8_t *body, int16_t slot,
                                 const ow_close181_globals *g,
                                 const ow_close181_ops *ops);
void ow_mission_sim_tick(const ow_close181_globals *g,
                         const ow_close181_ops *ops);
void ow_unit_stats_init_by_type(int32_t slot, int32_t type_id,
                                uint8_t *const *live_units_71b878);
void ow_player_local_actions_tick(int32_t slot, int32_t dt_ticks,
                                  const ow_close181_globals *g,
                                  const ow_close181_ops *ops);
void ow_player_sim_tick(const ow_close181_globals *g,
                        const ow_close181_ops *ops);

#endif /* OWHOOK_H */
