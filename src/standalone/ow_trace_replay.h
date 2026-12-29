#ifndef OW_TRACE_REPLAY_H
#define OW_TRACE_REPLAY_H

/* OpenOutwars: Original-Game Trace Parser, Replayer & Tick-by-Tick Diff Engine.
 *
 * Parses numeric-only OWTR v1 traces recorded by src/hook/trace.c from native
 * outwars.exe, feeds the exact per-tick input sequence and timestep into
 * openoutwars (ow_sim), and reports the exact first tick of divergence,
 * diverged field(s), original vs standalone values, and delta magnitude.
 */

#include "standalone/ow_peers.h"
#include "standalone/ow_sim.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OW_TRACE_SCHEMA_V1       1u
#define OW_TRACE_MAX_TRIGS       64u
#define OW_TRACE_MAX_UNITS       64u
#define OW_TRACE_DETAIL_CAP      512u
#define OW_TRACE_FIELDS_CAP      256u

/* Player mode flags (matching src/hook/trace.h OW_TR_MODE_*). */
enum {
    OW_TRACE_MODE_GLIDER     = 1u << 0,
    OW_TRACE_MODE_JET        = 1u << 1,
    OW_TRACE_MODE_UNDERWATER = 1u << 2,
    OW_TRACE_MODE_DEAD       = 1u << 3,
    OW_TRACE_MODE_END_QUEUED = 1u << 4
};

/* Unit state flags (matching src/hook/trace.h OW_TR_UFLAG_*). */
enum {
    OW_TRACE_UFLAG_ACTIVE       = 1u << 0,
    OW_TRACE_UFLAG_ALIVE        = 1u << 1,
    OW_TRACE_UFLAG_MATERIALIZED = 1u << 2,
    OW_TRACE_UFLAG_PLAYER       = 1u << 3
};

typedef struct ow_trace_unit {
    int32_t  unit_id;
    int32_t  pos[3];
    int32_t  hp;
    uint32_t state_flags;
} ow_trace_unit;

typedef struct ow_trace_frame {
    uint32_t      tick;
    int32_t       dt_ticks;
    uint32_t      dt_us;
    uint64_t      actions;
    int32_t       mouse_dx;
    int32_t       mouse_dy;
    int32_t       pos[3];
    int32_t       yaw;
    int32_t       pitch;
    int32_t       roll;
    int32_t       vel[3];
    int32_t       hp;
    int32_t       armour;
    int32_t       fuel;
    int32_t       weapon;
    int32_t       grounded;
    uint32_t      mode;
    int32_t       result;
    uint32_t      trig_count;
    int32_t       trigs[OW_TRACE_MAX_TRIGS];
    uint32_t      unit_count;
    ow_trace_unit units[OW_TRACE_MAX_UNITS];
    /* Optional fourth section, " | r=0x... c=...", either token alone too */
    int32_t       has_rng;   /* r= */
    uint32_t      rng_state; /* the game's rand() seed (0x4C65CF) as the tick began */
    int32_t       has_clock; /* c= */
    int32_t       clock_us;  /* mission clock total (0xA031A0) after the tick */
    /* e=: the rand() state as the tick ended. Only --trace-dump writes it,
     * for the standalone's frames; the recorder does not. */
    int32_t       has_rng_end;
    uint32_t      rng_end;
    /* p=: the same once the picture after the tick has come by all that moves
     * by itself (ow_picture.h). tools/emulate_game.py writes both as well. */
    int32_t       has_rng_picture;
    uint32_t      rng_picture;
    /* v=: how that picture's view is turned, and where it is seen from */
    int32_t       has_view;
    int32_t       view[3];
    int32_t       eye[3];
    /* s=, f=: what is asked of the sounds in the tick and in the frame after
     * it, as ow_sound_text writes it. m=: what that frame does with the music,
     * as ow_music_text writes it. The frames that a replay hands on have the
     * text, those from a file a hash of it, and 0 for none. */
    const char   *sounds[3];
    uint32_t      sounds_sum[3];
    /* Of a network game (tools/emulate_network.py), by OW_TRACE_NET_*: q=, b=, g=, o= and n=.
     * Those from a file belong to it. NULL for none */
    const char   *net[5];
} ow_trace_frame;

enum {
    OW_TRACE_NET_OTHERS = 0, /* q=: how the others stand and move */
    OW_TRACE_NET_POINTS = 1, /* b= */
    OW_TRACE_NET_FLAGS  = 2, /* g=: who has them, and the ball */
    OW_TRACE_NET_SENT   = 3, /* o=: his own messages, */
    OW_TRACE_NET_READ   = 4  /* n=: and those that have come */
};

#define OW_TRACE_WAITS 64 /* the last pictures before the first update of a network game */

typedef struct ow_trace_file {
    uint32_t        schema_version;
    char            mission[OW_MIS_LABEL_CAP];
    int32_t         original_sim;
    uint32_t        tick_rate;
    uint32_t        seed;
    int32_t         driver_id;
    /* Optional header keys: the rand() state on either side of
     * mission_load_entities (0x483258) */
    int32_t         has_rng_at_load;
    uint32_t        rng_at_load;
    int32_t         has_rng_after_load;
    uint32_t        rng_after_load;
    /* His hit points and armour before each update, for as long as he lives.
     * Without them he has what is left to him: 0, 0. */
    int32_t         whole[2];
    /* The level of detail (OW_DETAIL_*) at which it was played. What is drawn
     * takes random numbers, so a replay needs the same one. The caller sets
     * it, for a simulation does not know. */
    int32_t         has_detail;
    int32_t         detail;
    /* A network game (net=, wings=, players=) */
    int32_t         has_net;
    int32_t         net_delay;    /* after so many updates a message arrives */
    int32_t         net_leaves;   /* and after his last one he leaves, which the others hear of */
    uint32_t        net_clock;    /* microseconds of the machine's own clock in the first update, */
    uint32_t        net_pictures; /* and the frames until then, for the players have waited for one another */
    struct {
        int32_t  ticks, has_rng;
        uint32_t rng;
    } net_wait[OW_TRACE_WAITS];   /* the pictures of that time: how far each goes on, and the random numbers for it */
    uint32_t        net_wait_count;
    ow_peers_setup  net;
    ow_trace_frame *frames;
    uint32_t        frame_count;
    uint32_t        frame_cap;
    int32_t         has_footer;
    uint32_t        footer_ticks;
    int32_t         footer_result;
    int32_t         footer_pos[3];
    int32_t         footer_hp;
    int32_t         footer_armour;
} ow_trace_file;

typedef struct ow_trace_diff_opts {
    int32_t pos_tol;        /* World-unit L-inf tolerance on player pos (0 = exact) */
    int32_t angle_tol;      /* 4096-step angular tolerance on yaw/pitch/roll (0 = exact) */
    int32_t vel_tol;        /* Velocity tolerance (0 = exact) */
    int32_t stat_tol;       /* Tolerance on hp/armour/fuel (0 = exact) */
    int32_t unit_pos_tol;   /* Tolerance on unit pos (0 = exact) */
    int32_t check_vel;      /* 1 to compare vel[3], 0 to skip vel (default 1) */
    int32_t check_triggers; /* 1 to compare per-tick fired triggers (default 1) */
    int32_t check_units;    /* 1 to compare unit snapshots (default 1) */
    int32_t continuous;  /* use r= on frame zero only, keep checking every recorded boundary */
    const char *dump_path;  /* If set, write the standalone's frames here as OWTR v1
                               (same line format as src/hook/trace.c; default NULL) */
    /* If set, gets each of the standalone's frames as well */
    void      (*frame)(void *user, const ow_trace_frame *fr);
    void       *frame_user;
} ow_trace_diff_opts;

typedef struct ow_trace_diff_report {
    uint32_t ticks_compared;
    int32_t  matched;                 /* 1 if zero divergences, 0 otherwise */
    int32_t  first_div_tick;          /* -1 if matched, else exact tick index */
    char     first_div_fields[OW_TRACE_FIELDS_CAP];
    char     first_div_detail[OW_TRACE_DETAIL_CAP];
    double   first_div_delta;         /* Primary numeric delta magnitude at first div */

    /* Per-category first divergence ticks (-1 if never diverged). */
    int32_t  first_pos_tick;
    int32_t  first_heading_tick;
    int32_t  first_vel_tick;
    int32_t  first_hp_tick;
    int32_t  first_armour_tick;
    int32_t  first_fuel_tick;
    int32_t  first_weapon_tick;
    int32_t  first_grounded_tick;
    int32_t  first_mode_tick;
    int32_t  first_result_tick;
    int32_t  first_trigger_tick;
    int32_t  first_unit_tick;       /* roster, positions and HP */
    int32_t  first_unit_flags_tick; /* flags of units present in both */

    /* Maximum observed player position error (Euclidean) and tick. */
    double   max_pos_err;
    int32_t  max_pos_err_tick;

    /* Final-tick original vs standalone comparison. */
    int32_t  orig_final_pos[3];
    int32_t  sa_final_pos[3];
    int32_t  orig_final_hp;
    int32_t  sa_final_hp;
    int32_t  orig_final_armour;
    int32_t  sa_final_armour;
    int32_t  orig_final_fuel;
    int32_t  sa_final_fuel;
    int32_t  orig_final_grounded;
    int32_t  sa_final_grounded;
    int32_t  orig_final_result;
    int32_t  sa_final_result;
    uint32_t orig_total_triggers;
    uint32_t sa_total_triggers;

    /* The mission load's rand() draws (ow_unit_load_draws on the sim's
     * mission), started from the trace's rng_at_load when it has one.
     * load_rng: 1 when the load ends on the trace's rng_after_load, 0 when
     * it does not, -1 when the trace does not carry both states. */
    uint32_t load_draws;
    int32_t  load_rng;
    /* draws_first_div: the first tick after which the standalone's rand()
     * state differs from the explicit end state (e=) or, without it, the
     * next recorded tick's start. -1 when every such tick ends alike,
     * -2 when the trace has no comparable states.
     * draws_alike counts the ticks that end alike. */
    int32_t  draws_first_div;
    uint32_t draws_alike;
    /* Every pair of consecutive starts, including frames with an explicit
     * update end. The frame ends after the panel and the sounds. */
    int32_t  continuous;
    uint32_t synchronized_ticks;
    int32_t  frame_rng_first_div;
    uint32_t frame_rng_compared;
    uint32_t frame_rng_alike;
    /* The same for the state after the tick's picture (p=) */
    int32_t  picture_first_div;
    uint32_t pictures_alike;
    /* The same for what is asked of the sounds in the tick (s=). In the frame
     * after it (f=) dead03's comets are not at the same places:
     * tools/emulate_game.py compares all but those, and the music (m=). */
    int32_t  sounds_first_div;
    uint32_t sounds_alike;
    /* The same for the fields of a network game, OW_TRACE_NET_OTHERS to OW_TRACE_NET_SENT */
    int32_t  net_first_div[4];
    uint32_t net_alike[4];
} ow_trace_diff_report;

void ow_trace_diff_opts_defaults(ow_trace_diff_opts *opts);
void ow_trace_file_free(ow_trace_file *tf);

/* Parse OWTR v1 text buffer or file. Returns 0 on success, -1 on error. */
int ow_trace_parse(const char *text, ow_trace_file *out);
int ow_trace_load_file(const char *path, ow_trace_file *out);

/* Capture current standalone ow_sim state into an ow_trace_frame snapshot. */
void ow_trace_capture_sim_frame(const ow_sim *sim, uint32_t tick,
                                int32_t dt_ticks, uint32_t dt_us,
                                uint64_t actions, int32_t mdx, int32_t mdy,
                                const uint32_t *prev_trig_counts,
                                ow_trace_frame *out);

/* Format one frame as an OWTR v1 "T ..." line (with trailing newline), in the
 * same layout as the hook recorder's ow_trace_format_tick. Returns the length
 * written, or 0 if buf is too small. */
size_t ow_trace_format_frame(char *buf, size_t cap, const ow_trace_frame *fr);

/* Compare two frame snapshots directly (pure function, used in unit tests).
 * Returns 0 if equal within opts, 1 if diverged (filling detail/delta). */
int ow_trace_compare_frames(const ow_trace_frame *orig,
                            const ow_trace_frame *sa,
                            const ow_trace_diff_opts *opts,
                            char *out_fields, size_t fields_cap,
                            char *out_detail, size_t detail_cap,
                            double *out_delta,
                            uint32_t *out_cat_mask);

/* What the player does in an update and what the mission's clock says after it, before the update */
void ow_trace_give_input(ow_sim *sim, const ow_trace_file *trace, uint32_t i);

/* Of a network game: the text after net= in the header (0, or -1 when it makes no sense), its players
 * with the pictures drawn while they wait for one another (-1 without memory), and one more message in
 * a text, SLOT.HEX;SLOT.HEX... (returns its length). */
int    ow_trace_parse_net(const char *text, ow_trace_file *out);
int    ow_trace_net_begin(ow_sim *sim, const ow_trace_file *trace);
size_t ow_trace_put_message(const ow_peer_message *m, char *out, size_t at, size_t cap);

/* Replay recorded inputs through an initialized ow_sim and compare every tick
 * against the recorded trace. Returns 0 on success, -1 on invalid args. */
int ow_trace_replay_diff(ow_sim *sim, const ow_trace_file *trace,
                         const ow_trace_diff_opts *opts,
                         ow_trace_diff_report *out_report);

/* Serialize a diff report to JSON (returns bytes written or -1 on overflow). */
int ow_trace_format_report_json(const ow_trace_file *trace,
                                const ow_trace_diff_report *rep,
                                char *out_buf, size_t out_cap);

#ifdef __cplusplus
}
#endif

#endif /* OW_TRACE_REPLAY_H */
