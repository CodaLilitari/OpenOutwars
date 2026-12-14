#ifndef OW_REPLAY_H
#define OW_REPLAY_H

/* OpenOutwars Phase 4: Deterministic CSV Replay Loader & Runner.
 *
 * Replay CSV format (header optional, '#' lines ignored):
 *   frame,actions_hex,mouse_dx,mouse_dy[,dt_ms]
 * Example:
 *   # Mik01 deterministic walk toward Nav Charlie
 *   frame,actions_hex,mouse_dx,mouse_dy,dt_ms
 *   0,0x00,0.0,0.0,33
 *   1,0x01,590.32,0.0,33
 *   2,0x01,0.0,0.0,33
 *   2000,0x00,0.0,0.0,33
 *
 * Rows act as input keyframes: an entry's `actions_hex` remains held until the
 * next keyframe row (while `mouse_dx`/`mouse_dy` are applied only on that exact
 * keyframe tick so turn impulses are crisp and frame-exact!).
 */

#include "renderer/ow_sha256.h"
#include "standalone/ow_sim.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OW_REPLAY_TRAJ_CAP       64u
#define OW_REPLAY_MCP_MAX_FRAMES 100000u

typedef struct ow_replay_keyframe {
    uint64_t frame;
    uint32_t actions;
    float    mouse_dx;
    float    mouse_dy;
    uint32_t dt_ms; /* 0 = use default dt_ms */
} ow_replay_keyframe;

typedef struct ow_replay_script {
    ow_replay_keyframe *frames;
    uint32_t            count;
    uint32_t            cap;
    uint64_t            total_frames;
} ow_replay_script;

typedef struct ow_replay_sample {
    uint64_t tick;
    int32_t  pos[3];
    float    yaw_deg;
    int32_t  mission_result;
} ow_replay_sample;

typedef struct ow_replay_result {
    uint64_t         frames_executed;
    int32_t          mission_result;
    int              victory;
    uint32_t         fired_trigger_count;
    int32_t          final_pos[3];
    char             state_hash[OW_SHA256_HEX_SIZE];
    uint32_t         trajectory_count;
    ow_replay_sample trajectory[OW_REPLAY_TRAJ_CAP];
} ow_replay_result;

int  ow_replay_parse_csv(const char *csv_text, ow_replay_script *out);
int  ow_replay_load_csv_file(const char *path, ow_replay_script *out);
void ow_replay_free(ow_replay_script *script);

/* Execute replay script on an initialized ow_sim (stops early on victory/failure
 * unless stop_on_end == 0). */
int  ow_replay_run(ow_sim *sim, const ow_replay_script *script,
                   uint32_t default_dt_ms, int stop_on_end,
                   ow_replay_result *out_res);

#ifdef __cplusplus
}
#endif

#endif /* OW_REPLAY_H */
