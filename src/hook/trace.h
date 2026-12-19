#ifndef OW_HOOK_TRACE_H
#define OW_HOOK_TRACE_H

/* OpenOutwars Phase 2 -> Standalone Ground-Truth Trace Recorder (OWTR v1).
 *
 * Strictly opt-in via OW_TRACE_OUT=<path>:
 *   - When OW_TRACE_OUT is unset or empty, ow_trace_enabled() returns 0 and
 *     dinput.dll executes the untouched Phase 2 / Phase 3 path with zero
 *     overhead and zero log output.
 *   - When OW_TRACE_OUT is set, OW_TRACE_ORIGINAL_SIM defaults to 1: only
 *     minimal observer trampolines are installed so the original outwars.exe
 *     simulation, physics, collision, AI, combat, and trigger routines execute
 *     unmodified while per-tick numeric state and inputs are recorded.
 *   - Trace files contain numbers and fixed ASCII schema keywords only (no
 *     game binaries, assets, text strings, or screenshots).
 */

#include <stddef.h>
#include <stdint.h>

#define OW_TRACE_SCHEMA_VERSION 1u
#define OW_TRACE_PATH_CAP       512u
#define OW_TRACE_MISSION_CAP    64u
#define OW_TRACE_MAX_TRIG_TICK  64u
#define OW_TRACE_MAX_UNITS      64u
#define OW_TRACE_MAX_KEYFRAMES  4096u

/* Digital action bitmask matching src/standalone/ow_sim.h OW_SIM_ACT_*. */
#define OW_TR_ACT_FORWARD        (1u << 0)
#define OW_TR_ACT_BACK           (1u << 1)
#define OW_TR_ACT_STRAFE_LEFT    (1u << 2)
#define OW_TR_ACT_STRAFE_RIGHT   (1u << 3)
#define OW_TR_ACT_TURN_LEFT      (1u << 4)
#define OW_TR_ACT_TURN_RIGHT     (1u << 5)
#define OW_TR_ACT_JUMP           (1u << 6)
#define OW_TR_ACT_CROUCH         (1u << 7)
#define OW_TR_ACT_FIRE_PRIMARY   (1u << 8)
#define OW_TR_ACT_FIRE_SECONDARY (1u << 9)
#define OW_TR_ACT_CAMERA_TOGGLE  (1u << 10)
#define OW_TR_ACT_USE            (1u << 11)
#define OW_TR_ACT_GLIDER         (1u << 12)
#define OW_TR_ACT_RELOAD         (1u << 13)
#define OW_TR_ACT_WEAP_NEXT      (1u << 14)
#define OW_TR_ACT_WEAP_PREV      (1u << 15)
#define OW_TR_ACT_USE_SWITCH     (1u << 16)
#define OW_TR_ACT_REMOTE_DET     (1u << 17)
#define OW_TR_ACT_CROUCH_TOGGLE  (1u << 18)
#define OW_TR_ACT_SUIT_NEXT      (1u << 19)

/* Player mode bitmask in OWTR tick lines. */
#define OW_TR_MODE_GLIDER     (1u << 0)
#define OW_TR_MODE_JET        (1u << 1)
#define OW_TR_MODE_UNDERWATER (1u << 2)
#define OW_TR_MODE_DEAD       (1u << 3)
#define OW_TR_MODE_END_QUEUED (1u << 4)

/* Unit state_flags bitmask in OWTR tick lines. */
#define OW_TR_UFLAG_ACTIVE       (1u << 0)
#define OW_TR_UFLAG_ALIVE        (1u << 1)
#define OW_TR_UFLAG_MATERIALIZED (1u << 2)
#define OW_TR_UFLAG_PLAYER       (1u << 3)

/* Built-in trace input driver IDs. */
#define OW_TR_DRIVER_IDLE        0
#define OW_TR_DRIVER_MIK01_ROUTE 1
#define OW_TR_DRIVER_SCRIPT      2
#define OW_TR_DRIVER_MANUAL      99

typedef void (*ow_trace_log_fn)(const char *msg);
typedef void *(*ow_trace_tramp_fn)(const uint8_t *site, int stolen);
typedef int (*ow_trace_jmp_fn)(uint8_t *site, const void *target, int stolen);

typedef struct ow_trace_keyframe {
    uint32_t tick;
    uint32_t actions;
    int32_t  mouse_dx;
    int32_t  mouse_dy;
} ow_trace_keyframe;

typedef struct ow_trace_unit_snap {
    int32_t  unit_id;
    int32_t  x;
    int32_t  y;
    int32_t  z;
    int32_t  hp;
    uint32_t state_flags;
} ow_trace_unit_snap;

typedef struct ow_trace_tick_snap {
    uint32_t tick;
    int32_t  dt_ticks;
    uint32_t dt_us;
    uint32_t actions;
    int32_t  mouse_dx;
    int32_t  mouse_dy;
    int32_t  px, py, pz;
    int32_t  yaw, pitch, roll;
    int32_t  vx, vy, vz;
    int32_t  hp;
    int32_t  armour;
    int32_t  fuel;
    int32_t  weapon;
    int32_t  grounded;
    uint32_t mode;
    int32_t  result;
    uint32_t trig_count;
    int32_t  trigs[OW_TRACE_MAX_TRIG_TICK];
    uint32_t unit_count;
    ow_trace_unit_snap units[OW_TRACE_MAX_UNITS];
    int32_t  has_rng;   /* rng_state is set: write it in the fourth section */
    uint32_t rng_state; /* the game's rand() seed (0x4C65CF) as the tick began */
    int32_t  has_clock; /* clock_us is set: write it in the fourth section */
    int32_t  clock_us;  /* mission clock after the tick: the objective block's
                         * microsecond total (0xA031A0), which triggers_update
                         * (0x4843FC) advances inside mission_sim_tick */
} ow_trace_tick_snap;

/* The rand() state on either side of mission_load_entities (0x483258),
 * written into the header as rng_at_load= and rng_after_load=. */
typedef struct ow_trace_load_rng {
    int32_t  have_at_load;
    uint32_t at_load;
    int32_t  have_after_load;
    uint32_t after_load;
} ow_trace_load_rng;

typedef struct ow_trace_route_state {
    int32_t stage;
    int32_t prev_yaw;
    int32_t valid;
} ow_trace_route_state;

typedef struct ow_trace_observer_targets {
    const void *loading_screen;
    const void *mission_run;
    const void *mission_sim_tick;
    const void *trigger_fire;
    const void *trigger_match;
    const void *message_pump;
    const void *display_set_mode;
    const void *settings_save;
    const void *load_entities; /* mission_load_entities (0x483258) */
} ow_trace_observer_targets;

/* Environment probe & state queries (safe inside DllMain: env vars only). */
void        ow_trace_probe_env(ow_trace_log_fn log_fn);
int         ow_trace_enabled(void);
int         ow_trace_original_sim(void);
int         ow_trace_windowed(void);
int         ow_trace_force_sw(void);
const char *ow_trace_mission(void);
void        ow_trace_shutdown(void);

/* Install minimal observer trampolines for OW_TRACE_ORIGINAL_SIM=1 mode.
 * Returns number of observers installed (0 on error). */
int ow_trace_install_observers(uint8_t *exe_base,
                               const ow_trace_observer_targets *targets,
                               ow_trace_tramp_fn make_tramp,
                               ow_trace_jmp_fn apply_jmp,
                               ow_trace_log_fn log_fn);

/* Accessors to original trampolines (non-NULL only in original-sim trace mode). */
void *ow_trace_orig_loading_screen(void);
void *ow_trace_orig_mission_run(void);
void *ow_trace_orig_mission_sim_tick(void);
void *ow_trace_orig_trigger_fire(void);
void *ow_trace_orig_trigger_match(void);
void *ow_trace_orig_message_pump(void);
void *ow_trace_orig_display_set_mode(void);
void *ow_trace_orig_load_entities(void);

/* Runtime trace lifecycle hooks (called by dinput_proxy adapters when active). */
void ow_trace_keep_window_active(uint8_t *exe_base);
void ow_trace_prepare_display_mode(uint8_t *exe_base, uint8_t *display_obj);
void ow_trace_on_mission_begin(uint8_t *exe_base);
void ow_trace_on_mission_end(uint8_t *exe_base, int32_t mission_ret);
/* Reads the game's rand() seed; set by the proxy so that each tick line
 * records the state the tick starts from (" | r=0x...", optional). */
typedef uint32_t (*ow_trace_rng_fn)(void);
void ow_trace_set_rng_reader(ow_trace_rng_fn fn);
/* Called by the mission_load_entities adapter: at_end 0 as the load
 * begins, 1 as it returns. The next header carries both states. */
void ow_trace_note_load_rng(int at_end);
void ow_trace_pre_sim_tick(uint8_t *exe_base);
void ow_trace_post_sim_tick(uint8_t *exe_base);
void ow_trace_note_trigger(int32_t trigger_index);
void ow_trace_note_trigger_ptr(uint8_t *exe_base, const uint8_t *trig_ptr);

/* Pure portable helpers exposed for unit tests (src/hook/test_trace.c). */
int      ow_trace_parse_script_csv(const char *text, ow_trace_keyframe *out,
                                   uint32_t cap, uint32_t *out_count);
uint32_t ow_trace_eval_script(const ow_trace_keyframe *kfs, uint32_t count,
                              uint32_t tick, uint32_t *held_actions,
                              uint32_t *cursor, int32_t *out_mdx,
                              int32_t *out_mdy);
uint32_t ow_trace_mik01_route_step(ow_trace_route_state *st, uint32_t tick,
                                   int32_t px, int32_t py, int32_t yaw4096,
                                   int32_t end_queued);
void     ow_trace_sort_units(ow_trace_unit_snap *units, uint32_t count);
void     ow_trace_sort_unique_i32(int32_t *vals, uint32_t *count);
size_t   ow_trace_format_header(char *buf, size_t cap, const char *mission,
                                int original_sim, uint32_t tick_rate,
                                uint32_t seed, int driver_id,
                                const ow_trace_load_rng *load_rng);
size_t   ow_trace_format_tick(char *buf, size_t cap,
                              const ow_trace_tick_snap *snap);
size_t   ow_trace_format_footer(char *buf, size_t cap, uint32_t ticks,
                                int32_t final_result, int32_t px, int32_t py,
                                int32_t pz, int32_t hp, int32_t armour);
void     ow_trace_load_rng_note(ow_trace_load_rng *st, int at_end,
                                uint32_t state);
void     ow_trace_reset_for_test(void);

#endif /* OW_HOOK_TRACE_H */
