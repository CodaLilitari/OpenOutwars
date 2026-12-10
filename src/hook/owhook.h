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
void ow_mat3_mul_vec_t(const int32_t m[9], const int32_t v[3], int32_t out[3]);
void ow_mat3_mul_vec_i16(const int32_t m[9], const int16_t v[3], int32_t out[3]);
void ow_vec3_normalize(const int32_t v[3], int32_t out[3]);
int32_t ow_vec3_distance(const int32_t a[3], const int32_t b[3]);

/* vec.c: atan2 over the i16 table at 0x52D7A4 (513 entries), the
 * global-matrix premultiply, the float vertex transforms and projection
 * over the view globals (float matrix, offset, then centre/scale at
 * view[16..19]), and the angle wraps into [-0x7FF, 0x7FE]. */
int32_t ow_atan2_fixed(const int16_t *table, int32_t y, int32_t x);
void ow_mat3_mul_global(const int32_t g[9], const int32_t m[9], int32_t out[9]);
void ow_vec3_xform_f(const float *view, const float in[3], float out[3]);
void ow_vec3_xform_f_off(const float *view, const float in[3], float out[3]);
/* vec.c: vec3_xform_f16 (0x4C5FF8) - plain view matrix times
 * (i16 input + view[9..11] offset), rows accumulated
 * (x*m0 + y*m1) + z*m2; not the transpose order of
 * ow_vec3_xform_f_off, despite the shared offset. */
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
/* motion.c: motion_load_system (0x415E59). Tokenizes the
 * motion filename through the 0x4CEE94 state (path at
 * 0x5271F4), walks its dot extensions (0x4CEEFB takes the
 * char), checks the extension against ".bvh", scans config
 * lines (0x1000 buffer): "Frames:" alloccounts through
 * WORDS/COUNT arithmetic (0x4CF124/0x4CF180), "Time:" sets a
 * flag, "CHANNELS" accumulates a total; then opens the output
 * file (0x4CF513) and either registers frames by name
 * (stand-file equality checks against the four
 * motion\bvh30hz stand paths, 0x4CDEEC per frame) or writes
 * interpolated records (0x4CF2C8/0x4CF2FC/0x4CF240) and per-
 * frame channel values. */
typedef struct {
    const char **path_src; /* 0x5271F4 */
} ow_motion_globals;

typedef struct {
    int32_t (*call_regs)(uint32_t va, ow_cb_args *args);
} ow_motion_ops;

void ow_motion_load_system(const char *filename,
                           const ow_motion_globals *g,
                           const ow_motion_ops *ops);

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
 * 0x48 table bytes and the flag; set_skeleton writes the 18
 * skeleton-table pointers into an actor's 0x10-stride channel
 * slots, zeroing each slot's +0xC first. */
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
void ow_motion_apply(uint8_t *actor, const int32_t *sintab,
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
 * 8 floats at +0x2C.. (two vec3-ish groups and the u/v step
 * pair), grid ptr +0x50. Each present triangle (flag bit 0 at
 * +6 / +0xE) forms A = (f0+f1+f2) + h*4096 and B = h*4096 +
 * sum(dir_i * f_i * w_i) in x87 order; A < 0 or B >= 0 misses.
 * t = A/(A-B) maps to cell-local u/v (fistp rounding), bounds
 * and the shifted diagonal test decide, and a hit records the
 * triangle base and t. The second layer (grid +0x1C bit 0,
 * cell +0x14) only runs when the first produced no hit or its
 * first triangle is absent, and replaces the hit when nearer
 * or equal. Returns 1 on any hit. */
int32_t ow_heightfield_cell_ray_test(uint8_t *ray);

/* heightfield.c: hierarchy_raycast (0x4C8FD0, ret 0xC). Casts
 * the fixed-point segment p_ecx -> p_ebx against the node
 * hierarchy: transforms into node space (mat3 at node+0xB4,
 * origin dwords +0xEC..), normalizes the direction to 4.12 by
 * the rounded integer length (kept at scratch+4), walks the
 * 0x4C6990 sphere queue, clips per node-type (jump table at
 * 0x4C8F90 on the child record type byte), DDAs heightfield
 * grids through ow_heightfield_cell_ray_test, and leaves the
 * outcome in the result block at 0xF8D360 (returned). Scratch
 * is the block at 0xF8F944 shared with the cell test. */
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
    int32_t (*mission_load_text)(void);              /* 0x47916C */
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
    void (*hud_show_text)(const char *text, int32_t edx);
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
 * live unit record (0x530014 stride 0xE8): count from
 * live_unit_count - 1 (or a free slot found by scanning for
 * live_table[i] == count with a free slot behind), fail when
 * the type table at g_type_table holds a zero spawn position
 * index... see core. The class byte at +0x38 comes from the
 * 36-entry type table extracted from the compare chain;
 * squad members spawn at formation positions and run the
 * per-type weapon setup (0x453608 pairs, or the 0x49F2E0
 * rand-choice sequences for the eight marine types). */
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
     * ECX live */
    void (*vcall14)(const uint8_t *live, int32_t parent_idx);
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

#endif /* OWHOOK_H */
