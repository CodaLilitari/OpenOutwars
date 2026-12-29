/* OpenOutwars Stage 2: Authoritative Host / Client Multiplayer Session Runtime.
 *
 * Drives sim->players[0..7] over ANY ow_net_transport (loopback, webrtc, dplay, none)
 * using the OWP2 protocol ("ow-rel" reliable + 30Hz "ow-unrel" unreliable):
 *   - Host: assigns slots 0..7, validates & applies CLIENT_INPUT, steps remote
 *     players (or observes ow_combat_step when Stage 2 combat is linked), broadcasts
 *     30Hz WORLD_SNAPSHOT on "ow-unrel", and sends authoritative SPAWN / LOADOUT /
 *     DAMAGE_EVENT / KILL_EVENT / FLAG_EVENT / SCORE_SYNC / CHAT / MISSION_CHANGE /
 *     MATCH_END on "ow-rel". Registers with Outwars Dropzone and runs a background
 *     NAT-friendly WebRTC SDP/ICE relay loop when lobby_url is provided.
 *   - Client: sends HELLO + 30Hz CLIENT_INPUT, smoothly interpolates remote players
 *     from WORLD_SNAPSHOT, reconciles local player state, handles chat/kill/flag/
 *     score events, and auto-downloads custom .MIS maps via ow_net_download_mission
 *     or Dropzone /mission/{name}.
 */

#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
#  if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#    define _DARWIN_C_SOURCE 1
#  endif
#  if !defined(_POSIX_C_SOURCE)
#    define _POSIX_C_SOURCE 200809L
#  endif
#endif

#include "standalone/ow_net_proto.h"
#include "standalone/ow_combat.h"
#if !defined(__EMSCRIPTEN__)
#include "net/ow_net_http.h"
#endif

#include <ctype.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if !defined(OW_STANDALONE_HAVE_NET) || OW_STANDALONE_HAVE_NET

#if !defined(__EMSCRIPTEN__)
#  if defined(_WIN32)
#    ifndef WIN32_LEAN_AND_MEAN
#      define WIN32_LEAN_AND_MEAN
#    endif
#    include <windows.h>
#    include <process.h>
typedef CRITICAL_SECTION ow_sess_mutex_t;
#    define ow_smtx_init(m)    InitializeCriticalSection(m)
#    define ow_smtx_destroy(m) DeleteCriticalSection(m)
#    define ow_smtx_lock(m)    EnterCriticalSection(m)
#    define ow_smtx_unlock(m)  LeaveCriticalSection(m)
#  else
#    include <pthread.h>
#    include <time.h>
#    include <unistd.h>
typedef pthread_mutex_t ow_sess_mutex_t;
#    define ow_smtx_init(m)    pthread_mutex_init((m), NULL)
#    define ow_smtx_destroy(m) pthread_mutex_destroy(m)
#    define ow_smtx_lock(m)    pthread_mutex_lock(m)
#    define ow_smtx_unlock(m)  pthread_mutex_unlock(m)
#  endif
#endif

#ifndef OW_PI_F
#define OW_PI_F 3.14159265358979323846f
#endif

#define OW_SESS_CHAT_HIST_CAP 32u
#define OW_SESS_SNAP_PERIOD_MS 33u
#define OW_SESS_INPUT_PERIOD_MS 33u
#define OW_SESS_HELLO_RETRY_MS 500u

/* Additional OWP2 codec entrypoints defined in ow_net_proto.c */
extern int ow_net_proto_pack_mission_change(const char *mission, const char *custom_mis_url,
                                            uint8_t mp_mode, uint32_t seed, uint32_t seq,
                                            uint8_t *out, size_t cap, size_t *out_len);
extern int ow_net_proto_unpack_mission_change(const uint8_t *buf, size_t len,
                                              char *out_mission, size_t mission_cap,
                                              char *out_url, size_t url_cap,
                                              uint8_t *out_mp_mode, uint32_t *out_seed,
                                              uint32_t *out_seq);
extern int ow_net_proto_pack_spawn(int32_t player_slot, const int32_t pos[3], float yaw_deg,
                                   int32_t hp, int32_t armor, int32_t suit_class,
                                   uint32_t seq, uint8_t *out, size_t cap, size_t *out_len);
extern int ow_net_proto_unpack_spawn(const uint8_t *buf, size_t len,
                                     int32_t *out_slot, int32_t out_pos[3], float *out_yaw_deg,
                                     int32_t *out_hp, int32_t *out_armor, int32_t *out_suit_class,
                                     uint32_t *out_seq);
extern int ow_net_proto_pack_score_sync(const int32_t team_scores[2],
                                        const int16_t player_scores[OW_SIM_MAX_PLAYERS],
                                        const int16_t player_kills[OW_SIM_MAX_PLAYERS],
                                        const int16_t player_deaths[OW_SIM_MAX_PLAYERS],
                                        uint32_t seq, uint8_t *out, size_t cap, size_t *out_len);
extern int ow_net_proto_unpack_score_sync(const uint8_t *buf, size_t len,
                                          int32_t out_team_scores[2],
                                          int16_t out_player_scores[OW_SIM_MAX_PLAYERS],
                                          int16_t out_player_kills[OW_SIM_MAX_PLAYERS],
                                          int16_t out_player_deaths[OW_SIM_MAX_PLAYERS],
                                          uint32_t *out_seq);
extern int ow_net_proto_pack_match_end(int32_t winner_slot, int32_t winner_team,
                                       const int32_t team_scores[2], uint32_t seq,
                                       uint8_t *out, size_t cap, size_t *out_len);
extern int ow_net_proto_unpack_match_end(const uint8_t *buf, size_t len,
                                         int32_t *out_winner_slot, int32_t *out_winner_team,
                                         int32_t out_team_scores[2], uint32_t *out_seq);

/* Internal HTTP helper defined in ow_lobby_client.c */
extern int ow_lobby_http_request(const char *url, const char *method,
                                 const char *extra_header_name, const char *extra_header_val,
                                 const uint8_t *req_body, size_t req_len,
                                 uint32_t timeout_ms, size_t max_resp_bytes,
                                 uint32_t *out_status, uint8_t **out_body, size_t *out_len);

/* Extra session helpers exposed to ow_wasm_mp.c and tests */
int ow_net_session_host_apply_damage(ow_net_session *sess, ow_sim *sim,
                                     int32_t attacker_slot, int32_t victim_slot,
                                     int32_t raw_dmg, int32_t min_dmg, int32_t weapon_id,
                                     const float dir[3]);
int ow_net_session_host_change_mission(ow_net_session *sess, ow_sim *sim,
                                       const char *mission, const char *custom_mis_url,
                                       uint8_t mp_mode, uint32_t seed);
int ow_net_session_serialize_chat_json(const ow_net_session *sess,
                                       char *out_buf, size_t out_cap);
int ow_net_session_serialize_roster_json(const ow_net_session *sess, const ow_sim *sim,
                                         char *out_buf, size_t out_cap);
uint32_t ow_net_session_get_chat_count(const ow_net_session *sess);
int ow_net_session_get_last_downloaded_mission(const ow_net_session *sess,
                                               char *out_buf, size_t out_cap);

typedef struct ow_remote_interp {
    int     valid;
    float   prev_pos[3];
    float   target_pos[3];
    float   prev_yaw;
    float   target_yaw;
    float   elapsed_s;
    float   duration_s;
} ow_remote_interp;

struct ow_net_session {
    ow_net_session_role role;
    ow_net_transport   *transport;
    int                 connected;
    int                 welcomed;
    int                 hello_sent;
    int32_t             local_slot;
    uint32_t            local_peer_id;
    uint32_t            max_players;
    uint8_t             mp_mode;
    uint32_t            seed;

    char                backend[32];
    char                callsign[OW_NET_NAME_CAP];
    char                session_name[OW_NET_NAME_CAP];
    char                mission[OW_NET_NAME_CAP];
    char                password[OW_NET_NAME_CAP];
    char                signal_url[256];
    char                lobby_url[256];
    char                room[64];
    char                custom_missions_dir[256];
    char                serve_missions_dir[256];
    char                custom_mis_url[256];
    char                last_downloaded_mis[256];
    uint16_t            local_signal_port;

    /* Dropzone registration & background relay state */
    int                 lobby_registered;
    char                lobby_game_id[64];
    char                lobby_host_token[128];
    char                lobby_poll_url[256];
    char                lobby_answer_url[256];
#if !defined(__EMSCRIPTEN__)
    ow_sess_mutex_t     relay_mtx;
    int                 relay_mtx_init;
    int                 relay_active;
    int                 relay_stop;
    uint32_t            relay_cur_players;
#  if defined(_WIN32)
    HANDLE              relay_thread;
#  else
    pthread_t           relay_thread;
#  endif
#endif

    /* Sequence numbers & timers */
    uint32_t            rel_seq;
    uint32_t            snap_seq;
    uint32_t            input_seq;
    uint32_t            last_snap_seq;
    int                 has_snap;
    uint32_t            snap_accum_ms;
    uint32_t            input_accum_ms;
    uint32_t            hello_retry_ms;

    /* Telemetry counters */
    uint32_t            snapshots_tx;
    uint32_t            snapshots_rx;
    uint32_t            inputs_tx;
    uint32_t            inputs_rx;

    /* Per-slot host tracking & combat-delta detectors */
    uint64_t            host_elapsed_ms;
    uint32_t            slot_peer_ids[OW_SIM_MAX_PLAYERS];
    uint32_t            slot_last_input_seq[OW_SIM_MAX_PLAYERS];
    int                 slot_has_input[OW_SIM_MAX_PLAYERS];
    uint8_t             slot_welcomed[OW_SIM_MAX_PLAYERS];
    uint8_t             slot_spawned[OW_SIM_MAX_PLAYERS];
    uint8_t             slot_was_alive[OW_SIM_MAX_PLAYERS];
    uint8_t             slot_has_pending_loadout[OW_SIM_MAX_PLAYERS];
    ow_msg_loadout      slot_pending_loadout[OW_SIM_MAX_PLAYERS];
    uint8_t             slot_has_hello_ts[OW_SIM_MAX_PLAYERS];
    uint64_t            slot_last_hello_ms[OW_SIM_MAX_PLAYERS];
    uint8_t             slot_has_loadout_ts[OW_SIM_MAX_PLAYERS];
    uint64_t            slot_last_loadout_ms[OW_SIM_MAX_PLAYERS];
    uint64_t            slot_chat_last_ms[OW_SIM_MAX_PLAYERS];
    uint32_t            slot_chat_tokens[OW_SIM_MAX_PLAYERS];
    int32_t             prev_hp[OW_SIM_MAX_PLAYERS];
    int32_t             prev_kills[OW_SIM_MAX_PLAYERS];
    int32_t             prev_deaths[OW_SIM_MAX_PLAYERS];
    int32_t             prev_flag_state[OW_SIM_MAX_CTF_FLAGS];
    int32_t             prev_team_scores[2];
    int32_t             prev_match_over;

    /* Cached player summary for status JSON without requiring sim pointer */
    ow_msg_player_snap  cached_players[OW_SIM_MAX_PLAYERS];
    char                cached_callsigns[OW_SIM_MAX_PLAYERS][OW_NET_NAME_CAP];

    /* Client-side smooth interpolation for remote slots */
    ow_remote_interp    interp[OW_SIM_MAX_PLAYERS];

    /* Chat callback & recent history */
    ow_net_chat_cb      chat_cb;
    void               *chat_ctx;
    ow_msg_chat         chat_hist[OW_SESS_CHAT_HIST_CAP];
    uint32_t            chat_hist_count;
    uint32_t            chat_total_count;
};

/* ---------------------------------------------------------------------------
 * Small Utilities
 * --------------------------------------------------------------------------- */

static void copy_str(char *dst, size_t cap, const char *src)
{
    size_t n;
    if (dst == NULL || cap == 0u) return;
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }
    n = strlen(src);
    if (n >= cap) n = cap - 1u;
    if (n > 0u) memcpy(dst, src, n);
    dst[n] = '\0';
}

static int ci_eq(const char *a, const char *b)
{
    if (a == NULL || b == NULL) return 0;
    while (*a != '\0' && *b != '\0') {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
        a++;
        b++;
    }
    return (*a == '\0' && *b == '\0') ? 1 : 0;
}

static float norm_deg(float d)
{
    if (!isfinite(d)) return 0.0f;
    d = fmodf(d, 360.0f);
    if (d >= 180.0f) d -= 360.0f;
    else if (d < -180.0f) d += 360.0f;
    return d;
}

static float lerp_angle_deg(float a, float b, float t)
{
    float diff = norm_deg(b - a);
    return norm_deg(a + diff * t);
}

static int32_t sat_add_i32(int32_t a, int32_t b)
{
    int64_t sum = (int64_t)a + (int64_t)b;
    if (sum > (int64_t)INT32_MAX) return INT32_MAX;
    if (sum < (int64_t)INT32_MIN) return INT32_MIN;
    return (int32_t)sum;
}

static void sanitize_printable_text(char *s)
{
    char *r;
    char *w;
    if (s == NULL) return;
    r = s;
    w = s;
    while (*r != '\0') {
        unsigned char c = (unsigned char)*r++;
        if (c >= 0x20u && c != 0x7Fu) {
            *w++ = (char)c;
        }
    }
    *w = '\0';
}

static int32_t weapon_id_to_rifle_idx(int32_t weapon_id)
{
    switch (weapon_id) {
    case OW_WEAP_AUTO_RIFLE:    return 0;
    case OW_WEAP_FLAMETHROWER:  return 1;
    case OW_WEAP_FLECHETTE:     return 2;
    case OW_WEAP_PLASMA_CANNON: return 3;
    default:                    return -1;
    }
}

static int32_t weapon_id_to_heavy_idx(int32_t weapon_id)
{
    switch (weapon_id) {
    case OW_WEAP_ROCKET_POD:      return 0;
    case OW_WEAP_FRAG_GRENADE:    return 1;
    case OW_WEAP_GUIDED_MISSILE:  return 2;
    case OW_WEAP_NAPALM_GRENADE:  return 3;
    case OW_WEAP_ECM_GRENADE:     return 4;
    case OW_WEAP_SWARM_MISSILE:   return 5;
    case OW_WEAP_CLUSTER_GRENADE: return 6;
    case OW_WEAP_ANTI_JUMP:       return 7;
    case OW_WEAP_DESIGNATOR:      return 8;
    default:                      return -1;
    }
}

static int32_t weapon_id_to_mine_idx(int32_t weapon_id)
{
    switch (weapon_id) {
    case OW_WEAP_TIMED_MINE:  return 0;
    case OW_WEAP_PROX_MINE:   return 1;
    case OW_WEAP_REMOTE_MINE: return 2;
    default:                  return -1;
    }
}

static void pack_combat_loadout_indices(const ow_player_combat_ext *cs, int32_t out_w[5])
{
    if (out_w == NULL) return;
    if (cs == NULL ||
        (cs->weapon_ids[0] == 0 && cs->weapon_ids[1] == 0 && cs->weapon_ids[2] == 0 &&
         cs->weapon_ids[3] == 0 && cs->weapon_ids[4] == 0 && cs->weapon_ids[5] == 0)) {
        out_w[0] = 0;
        out_w[1] = 1;
        out_w[2] = 0;
        out_w[3] = 1;
        out_w[4] = 0;
        return;
    }
    out_w[0] = weapon_id_to_heavy_idx(cs->weapon_ids[2]);
    out_w[1] = weapon_id_to_heavy_idx(cs->weapon_ids[3]);
    out_w[2] = weapon_id_to_mine_idx(cs->weapon_ids[4]);
    out_w[3] = weapon_id_to_mine_idx(cs->weapon_ids[5]);
    out_w[4] = weapon_id_to_rifle_idx(cs->weapon_ids[1]);
}

static void tech_level_limits(const ow_sim *sim,
                              int32_t *max_suit, int32_t *max_heavy,
                              int32_t *max_mine, int32_t *max_rifle)
{
    int32_t tech = (sim != NULL) ? sim->mission.tech_level : 4;
    if (tech == 1) {
        *max_suit  = 2;
        *max_heavy = 4;
        *max_mine  = 1;
        *max_rifle = 2;
    } else if (tech == 2) {
        *max_suit  = 3;
        *max_heavy = 6;
        *max_mine  = 2;
        *max_rifle = 2;
    } else if (tech == 3) {
        *max_suit  = 4;
        *max_heavy = 7;
        *max_mine  = 2;
        *max_rifle = 3;
    } else {
        *max_suit  = 4;
        *max_heavy = 8;
        *max_mine  = 2;
        *max_rifle = 3;
    }
}

static int validate_loadout_rules(const ow_sim *sim, int32_t suit_class,
                                  int32_t gender, const int32_t weapons[5])
{
    int32_t max_suit, max_heavy, max_mine, max_rifle;
    if (weapons == NULL) return 0;
    tech_level_limits(sim, &max_suit, &max_heavy, &max_mine, &max_rifle);
    if (suit_class < 0 || suit_class > max_suit) return 0;
    if (gender != 0 && gender != 1) return 0;
    if (weapons[0] < -1 || weapons[0] > max_heavy) return 0;
    if (weapons[1] < -1 || weapons[1] > max_heavy) return 0;
    if (weapons[2] < -1 || weapons[2] > max_mine)  return 0;
    if (weapons[3] < -1 || weapons[3] > max_mine)  return 0;
    if (weapons[4] < -1 || weapons[4] > max_rifle) return 0;
    return 1;
}

static void sanitize_hello_loadout(const ow_sim *sim, ow_msg_hello *hello)
{
    int32_t max_suit, max_heavy, max_mine, max_rifle;
    if (hello == NULL) return;
    tech_level_limits(sim, &max_suit, &max_heavy, &max_mine, &max_rifle);
    if (hello->suit_class < 0) hello->suit_class = 1;
    if (hello->suit_class > max_suit) hello->suit_class = max_suit;
    hello->gender = hello->gender ? 1 : 0;
    if (hello->weapons[0] < -1 || hello->weapons[0] > max_heavy) hello->weapons[0] = -1;
    if (hello->weapons[1] < -1 || hello->weapons[1] > max_heavy) hello->weapons[1] = -1;
    if (hello->weapons[2] < -1 || hello->weapons[2] > max_mine)  hello->weapons[2] = -1;
    if (hello->weapons[3] < -1 || hello->weapons[3] > max_mine)  hello->weapons[3] = -1;
    if (hello->weapons[4] < -1 || hello->weapons[4] > max_rifle) hello->weapons[4] = -1;
}

static int slot_is_carrying_objective(const ow_sim *sim, int slot)
{
    uint32_t fi;
    const ow_combat_state *cstate;
    if (sim == NULL || slot < 0 || (uint32_t)slot >= OW_SIM_MAX_PLAYERS) return 0;
    for (fi = 0u; fi < OW_SIM_MAX_CTF_FLAGS; fi++) {
        if (sim->ctf_flags[fi].active &&
            sim->ctf_flags[fi].state == OW_FLAG_CARRIED &&
            sim->ctf_flags[fi].carrier_slot == slot) {
            return 1;
        }
    }
    if (sim->cyball_active && sim->cyball_carrier_slot == slot) {
        return 1;
    }
    if (sim->players[slot].combat.carrying_flag_team >= 0) {
        return 1;
    }
    cstate = ow_combat_get_state(sim);
    if (cstate != NULL && cstate->outball_active && cstate->outball_carrier_slot == slot) {
        return 1;
    }
    return 0;
}

static int32_t clamp_f64_to_i32(double v)
{
    if (!isfinite(v)) return 0;
    if (v >= (double)INT32_MAX) return INT32_MAX;
    if (v <= (double)INT32_MIN) return INT32_MIN;
    return (int32_t)llround(v);
}

static int16_t clamp_i16(int32_t v)
{
    if (v > 32767) return 32767;
    if (v < -32768) return -32768;
    return (int16_t)v;
}

static int32_t dist_3d_i32(const int32_t a[3], const int32_t b[3])
{
    double dx = (double)a[0] - (double)b[0];
    double dy = (double)a[1] - (double)b[1];
    double dz = (double)a[2] - (double)b[2];
    double d  = sqrt(dx * dx + dy * dy + dz * dz);
    if (!isfinite(d) || d >= (double)INT32_MAX) return INT32_MAX;
    return (int32_t)d;
}

#if !defined(__EMSCRIPTEN__)
static const char *mp_mode_label(uint8_t mode)
{
    switch (mode) {
    case OW_MP_MODE_ASSASSIN:     return "Assassin";
    case OW_MP_MODE_SMEAR_CYBORG: return "Smear the Cyborg";
    case OW_MP_MODE_TEAM_WAR:     return "Team War";
    case OW_MP_MODE_CTF:          return "Capture the Flag";
    case OW_MP_MODE_RUGBY:        return "Free For All";
    case OW_MP_MODE_FFA:
    default:                      return "Free For All";
    }
}
#endif

static void sess_record_chat(ow_net_session *sess, ow_sim *sim, const ow_msg_chat *chat)
{
    char line[280];
    if (sess == NULL || chat == NULL) return;
    if (sess->chat_hist_count < OW_SESS_CHAT_HIST_CAP) {
        sess->chat_hist[sess->chat_hist_count++] = *chat;
    } else {
        memmove(&sess->chat_hist[0], &sess->chat_hist[1],
                (OW_SESS_CHAT_HIST_CAP - 1u) * sizeof(ow_msg_chat));
        sess->chat_hist[OW_SESS_CHAT_HIST_CAP - 1u] = *chat;
    }
    sess->chat_total_count++;
    if (sim != NULL) {
        (void)snprintf(line, sizeof(line), "[%s] %s",
                       chat->sender[0] ? chat->sender : "Pilot", chat->text);
        ow_sim_push_text_message(sim, line);
    }
    if (sess->chat_cb != NULL) {
        sess->chat_cb(chat, sess->chat_ctx);
    }
}

/* ---------------------------------------------------------------------------
 * Bounded JSON Writer Helpers (for status / roster / chat JSON + relay JSON)
 * --------------------------------------------------------------------------- */

typedef struct ow_jw {
    char  *buf;
    size_t cap;
    size_t pos;
    int    overflow;
} ow_jw;

static void jw_raw(ow_jw *w, const char *s)
{
    size_t n;
    if (w->overflow || s == NULL) return;
    n = strlen(s);
    if (w->pos + n >= w->cap) {
        w->overflow = 1;
        return;
    }
    memcpy(w->buf + w->pos, s, n);
    w->pos += n;
    w->buf[w->pos] = '\0';
}

static void jw_str(ow_jw *w, const char *s)
{
    const unsigned char *p = (const unsigned char *)(s ? s : "");
    jw_raw(w, "\"");
    while (*p != '\0' && !w->overflow) {
        unsigned char c = *p++;
        char tmp[8];
        if (c == '"')       jw_raw(w, "\\\"");
        else if (c == '\\') jw_raw(w, "\\\\");
        else if (c == '\n') jw_raw(w, "\\n");
        else if (c == '\r') jw_raw(w, "\\r");
        else if (c == '\t') jw_raw(w, "\\t");
        else if (c < 0x20u) {
            (void)snprintf(tmp, sizeof(tmp), "\\u%04x", (unsigned)c);
            jw_raw(w, tmp);
        } else {
            tmp[0] = (char)c;
            tmp[1] = '\0';
            jw_raw(w, tmp);
        }
    }
    jw_raw(w, "\"");
}

/* ---------------------------------------------------------------------------
 * Dropzone Background WebRTC Signaling Relay Thread (Native Only)
 *
 * Bridges Dropzone's NAT-friendly relay queue:
 *   GET  /api/v1/games/{id}/poll-offers?wait_ms=250  (X-Host-Token)
 *   POST http://127.0.0.1:<local_signal_port>/offer  (local libdatachannel host)
 *   POST /api/v1/games/{id}/answer                   (X-Host-Token)
 *   POST /api/v1/games/{id}/heartbeat                (every 12s)
 * --------------------------------------------------------------------------- */

#if !defined(__EMSCRIPTEN__)

static uint64_t sess_now_ms(void)
{
#if defined(_WIN32)
    return (uint64_t)GetTickCount64();
#else
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0u;
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)(ts.tv_nsec / 1000000L);
#endif
}

static void sess_sleep_ms(uint32_t ms)
{
#if defined(_WIN32)
    Sleep(ms);
#else
    struct timespec ts;
    ts.tv_sec  = (time_t)(ms / 1000u);
    ts.tv_nsec = (long)((ms % 1000u) * 1000000u);
    (void)nanosleep(&ts, NULL);
#endif
}

static const char *rj_ws(const char *p)
{
    while (p != NULL && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) p++;
    return p;
}

static const char *rj_skip_str(const char *p)
{
    if (p == NULL || *p != '"') return p;
    p++;
    while (*p != '\0') {
        if (*p == '\\' && p[1] != '\0') p += 2;
        else if (*p == '"') return p + 1;
        else p++;
    }
    return p;
}

static const char *rj_skip_val(const char *p)
{
    p = rj_ws(p);
    if (p == NULL || *p == '\0') return p;
    if (*p == '"') return rj_skip_str(p);
    if (*p == '{' || *p == '[') {
        char open = *p;
        char close = (open == '{') ? '}' : ']';
        int depth = 0;
        while (*p != '\0') {
            if (*p == '"') { p = rj_skip_str(p); continue; }
            if (*p == open) depth++;
            else if (*p == close) { depth--; if (depth == 0) return p + 1; }
            p++;
        }
        return p;
    }
    while (*p != '\0' && *p != ',' && *p != '}' && *p != ']' &&
           *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') p++;
    return p;
}

static int rj_decode_str(const char *p, char *out, size_t cap)
{
    size_t w = 0u;
    if (p == NULL || *p != '"' || out == NULL || cap == 0u) return 0;
    p++;
    while (*p != '\0' && *p != '"') {
        char ch;
        if (*p == '\\') {
            p++;
            if (*p == '\0') return 0;
            switch (*p) {
            case '"':  ch = '"';  p++; break;
            case '\\': ch = '\\'; p++; break;
            case '/':  ch = '/';  p++; break;
            case 'r':  ch = '\r'; p++; break;
            case 'n':  ch = '\n'; p++; break;
            case 't':  ch = '\t'; p++; break;
            default:   ch = *p++; break;
            }
        } else {
            ch = *p++;
        }
        if (w + 1u < cap) out[w++] = ch;
    }
    if (*p != '"') return 0;
    out[w] = '\0';
    return 1;
}

static const char *rj_obj_find(const char *obj, const char *key)
{
    const char *p = rj_ws(obj);
    size_t klen;
    if (p == NULL || *p != '{' || key == NULL) return NULL;
    klen = strlen(key);
    p++;
    while (*p != '\0') {
        char cur[64];
        p = rj_ws(p);
        if (*p == '}') return NULL;
        if (*p == ',') { p++; continue; }
        if (*p != '"') return NULL;
        if (!rj_decode_str(p, cur, sizeof(cur))) return NULL;
        p = rj_skip_str(p);
        p = rj_ws(p);
        if (*p != ':') return NULL;
        p = rj_ws(p + 1);
        if (strlen(cur) == klen && strcmp(cur, key) == 0) return p;
        p = rj_skip_val(p);
    }
    return NULL;
}

/* Extract raw JSON slice (including quotes or brackets) for a key so SDP/candidates forward verbatim. */
static int rj_obj_copy_raw(const char *obj, const char *key, char *out, size_t cap)
{
    const char *v = rj_obj_find(obj, key);
    const char *end;
    size_t len;
    if (v == NULL || out == NULL || cap == 0u) return 0;
    end = rj_skip_val(v);
    len = (size_t)(end - v);
    if (len == 0u || len >= cap) return 0;
    memcpy(out, v, len);
    out[len] = '\0';
    return 1;
}

static void relay_forward_single_offer(ow_net_session *sess, const char *offer_obj)
{
    char offer_id[128] = "";
    char *guid_raw = NULL;
    char *callsign_raw = NULL;
    char *pass_raw = NULL;
    char *sdp_raw = NULL;
    char *cands_raw = NULL;
    char *req_buf = NULL;
    char *ans_buf = NULL;
    char *ans_sdp = NULL;
    char *ans_cands = NULL;
    char local_url[128];
    uint32_t local_status = 0u;
    uint8_t *local_body = NULL;
    size_t local_len = 0u;
    uint32_t ans_status = 0u;
    const char *oid_v = rj_obj_find(offer_obj, "offer_id");

    if (oid_v == NULL || !rj_decode_str(oid_v, offer_id, sizeof(offer_id)) || offer_id[0] == '\0') {
        return;
    }

    guid_raw     = (char *)calloc(1u, 128u);
    callsign_raw = (char *)calloc(1u, 256u);
    pass_raw     = (char *)calloc(1u, 256u);
    sdp_raw      = (char *)calloc(1u, 24576u);
    cands_raw    = (char *)calloc(1u, 24576u);
    req_buf      = (char *)calloc(1u, 52000u);
    ans_buf      = (char *)calloc(1u, 52000u);
    ans_sdp      = (char *)calloc(1u, 24576u);
    ans_cands    = (char *)calloc(1u, 24576u);
    if (guid_raw == NULL || callsign_raw == NULL || pass_raw == NULL ||
        sdp_raw == NULL || cands_raw == NULL || req_buf == NULL || ans_buf == NULL ||
        ans_sdp == NULL || ans_cands == NULL) {
        goto done;
    }

    if (!rj_obj_copy_raw(offer_obj, "guid", guid_raw, 128u)) {
        copy_str(guid_raw, 128u, "\"" OW_OUTWARS_APP_GUID_STR "\"");
    }
    if (!rj_obj_copy_raw(offer_obj, "callsign", callsign_raw, 256u)) {
        copy_str(callsign_raw, 256u, "\"Guest\"");
    }
    if (!rj_obj_copy_raw(offer_obj, "password", pass_raw, 256u)) {
        copy_str(pass_raw, 256u, "\"\"");
    }
    if (!rj_obj_copy_raw(offer_obj, "sdp", sdp_raw, 24576u)) {
        goto done;
    }
    if (!rj_obj_copy_raw(offer_obj, "candidates", cands_raw, 24576u)) {
        copy_str(cands_raw, 24576u, "[]");
    }

    (void)snprintf(req_buf, 52000u,
                   "{\"guid\":%s,\"callsign\":%s,\"password\":%s,\"sdp\":%s,\"candidates\":%s}",
                   guid_raw, callsign_raw, pass_raw, sdp_raw, cands_raw);
    (void)snprintf(local_url, sizeof(local_url),
                   "http://127.0.0.1:%u/offer", (unsigned)sess->local_signal_port);

    if (ow_lobby_http_request(local_url, "POST", NULL, NULL,
                              (const uint8_t *)req_buf, strlen(req_buf),
                              6000u, 65536u, &local_status, &local_body, &local_len) == OW_NET_OK &&
        local_status == 200u && local_body != NULL) {
        char peer_raw[32] = "2";
        char host_raw[32] = "1";
        uint32_t cur_p = 1u;

        (void)rj_obj_copy_raw((const char *)local_body, "peer_id", peer_raw, sizeof(peer_raw));
        (void)rj_obj_copy_raw((const char *)local_body, "host_peer_id", host_raw, sizeof(host_raw));
        ans_sdp[0] = '\0';
        copy_str(ans_cands, 24576u, "[]");
        if (rj_obj_copy_raw((const char *)local_body, "sdp", ans_sdp, 24576u)) {
            ow_jw jw;
            char num_buf[64];
            (void)rj_obj_copy_raw((const char *)local_body, "candidates", ans_cands, 24576u);
            ow_smtx_lock(&sess->relay_mtx);
            cur_p = sess->relay_cur_players;
            ow_smtx_unlock(&sess->relay_mtx);
            jw.buf = ans_buf;
            jw.cap = 52000u;
            jw.pos = 0u;
            jw.overflow = 0;
            ans_buf[0] = '\0';
            jw_raw(&jw, "{\"offer_id\":");
            jw_str(&jw, offer_id);
            jw_raw(&jw, ",\"status\":\"ok\",\"peer_id\":");
            jw_raw(&jw, peer_raw);
            jw_raw(&jw, ",\"host_peer_id\":");
            jw_raw(&jw, host_raw);
            jw_raw(&jw, ",\"sdp\":");
            jw_raw(&jw, ans_sdp);
            jw_raw(&jw, ",\"candidates\":");
            jw_raw(&jw, ans_cands);
            (void)snprintf(num_buf, sizeof(num_buf), ",\"cur_players\":%u}", (unsigned)cur_p);
            jw_raw(&jw, num_buf);
            if (!jw.overflow) {
                (void)ow_lobby_http_request(sess->lobby_answer_url, "POST",
                                            "X-Host-Token", sess->lobby_host_token,
                                            (const uint8_t *)ans_buf, jw.pos,
                                            4000u, 16384u, &ans_status, NULL, NULL);
            }
        }
    } else {
        const char *st = (local_status == 403u) ? "auth"
                       : (local_status == 503u) ? "full" : "rejected";
        ow_jw jw;
        jw.buf = ans_buf;
        jw.cap = 52000u;
        jw.pos = 0u;
        jw.overflow = 0;
        ans_buf[0] = '\0';
        jw_raw(&jw, "{\"offer_id\":");
        jw_str(&jw, offer_id);
        jw_raw(&jw, ",\"status\":");
        jw_str(&jw, st);
        jw_raw(&jw, ",\"error\":\"local host rejected offer\"}");
        if (!jw.overflow) {
            (void)ow_lobby_http_request(sess->lobby_answer_url, "POST",
                                        "X-Host-Token", sess->lobby_host_token,
                                        (const uint8_t *)ans_buf, jw.pos,
                                        4000u, 16384u, &ans_status, NULL, NULL);
        }
    }

done:
    free(local_body);
    free(guid_raw);
    free(callsign_raw);
    free(pass_raw);
    free(sdp_raw);
    free(cands_raw);
    free(req_buf);
    free(ans_buf);
    free(ans_sdp);
    free(ans_cands);
}

static void relay_loop_body(ow_net_session *sess)
{
    uint64_t last_hb_ms = sess_now_ms();
    char poll_url[320];

    (void)snprintf(poll_url, sizeof(poll_url), "%s?wait_ms=250", sess->lobby_poll_url);

    for (;;) {
        int stop = 0;
        uint32_t cur_p = 1u;
        uint64_t now;

        ow_smtx_lock(&sess->relay_mtx);
        stop  = sess->relay_stop;
        cur_p = sess->relay_cur_players;
        ow_smtx_unlock(&sess->relay_mtx);
        if (stop) break;

        if (sess->lobby_poll_url[0] != '\0' && sess->local_signal_port != 0u) {
            uint32_t status = 0u;
            uint8_t *body = NULL;
            size_t blen = 0u;
            if (ow_lobby_http_request(poll_url, "GET",
                                      "X-Host-Token", sess->lobby_host_token,
                                      NULL, 0u, 2000u, 131072u,
                                      &status, &body, &blen) == OW_NET_OK &&
                status == 200u && body != NULL) {
                const char *arr = rj_obj_find((const char *)body, "offers");
                if (arr != NULL && *arr == '[') {
                    const char *p = arr + 1;
                    while (*p != '\0') {
                        p = rj_ws(p);
                        if (*p == ']') break;
                        if (*p == ',') { p++; continue; }
                        if (*p == '{') {
                            relay_forward_single_offer(sess, p);
                        }
                        p = rj_skip_val(p);
                    }
                }
            } else {
                sess_sleep_ms(100u);
            }
            free(body);
        } else {
            sess_sleep_ms(200u);
        }

        now = sess_now_ms();
        if (now >= last_hb_ms + 12000u) {
            last_hb_ms = now;
            (void)ow_lobby_heartbeat_game(sess->lobby_url, sess->lobby_game_id,
                                          sess->lobby_host_token, cur_p);
        }
    }
}

#if defined(_WIN32)
static unsigned __stdcall relay_thread_proc(void *arg)
{
    relay_loop_body((ow_net_session *)arg);
    return 0u;
}
#else
static void *relay_thread_proc(void *arg)
{
    relay_loop_body((ow_net_session *)arg);
    return NULL;
}
#endif

static void sess_stop_relay(ow_net_session *sess)
{
    if (sess == NULL || !sess->relay_mtx_init) return;
    ow_smtx_lock(&sess->relay_mtx);
    sess->relay_stop = 1;
    ow_smtx_unlock(&sess->relay_mtx);

    if (sess->relay_active) {
#if defined(_WIN32)
        if (sess->relay_thread != NULL) {
            (void)WaitForSingleObject(sess->relay_thread, INFINITE);
            CloseHandle(sess->relay_thread);
            sess->relay_thread = NULL;
        }
#else
        (void)pthread_join(sess->relay_thread, NULL);
#endif
        sess->relay_active = 0;
    }
}

static void sess_start_relay(ow_net_session *sess)
{
    if (sess == NULL || !sess->relay_mtx_init || sess->relay_active) return;
    ow_smtx_lock(&sess->relay_mtx);
    sess->relay_stop = 0;
    sess->relay_cur_players = 1u;
    ow_smtx_unlock(&sess->relay_mtx);

#if defined(_WIN32)
    {
        uintptr_t h = _beginthreadex(NULL, 0u, relay_thread_proc, sess, 0u, NULL);
        if (h != 0u) {
            sess->relay_thread = (HANDLE)h;
            sess->relay_active = 1;
        }
    }
#else
    if (pthread_create(&sess->relay_thread, NULL, relay_thread_proc, sess) == 0) {
        sess->relay_active = 1;
    }
#endif
}

#endif /* !__EMSCRIPTEN__ */

/* ---------------------------------------------------------------------------
 * Transport Factory & Spawn Helpers
 * --------------------------------------------------------------------------- */

static ow_net_transport *create_transport_by_name(const char *backend)
{
    if (backend == NULL || ci_eq(backend, "webrtc")) {
        return ow_net_create_webrtc();
    }
    if (ci_eq(backend, "loopback")) {
        return ow_net_create_loopback();
    }
#if !defined(__EMSCRIPTEN__)
    if (ci_eq(backend, "dplay")) {
        return ow_net_create_dplay_bridge();
    }
#endif
    return ow_net_create_none();
}

static void compute_spawn_pos(const ow_sim *sim, int32_t slot, int32_t out_pos[3], float *out_yaw)
{
    int32_t base_x = 0, base_y = 0, base_z = 32;
    if (sim != NULL && sim->loaded) {
        base_x = sim->player.pos[0];
        base_y = sim->player.pos[1];
        base_z = sim->player.pos[2];
    }
    /* Stagger spawn slots in a ring around base position so players never overlap. */
    if (slot > 0) {
        float ang = (float)(slot - 1) * (OW_PI_F * 0.5f);
        base_x += (int32_t)lroundf(cosf(ang) * 420.0f);
        base_y += (int32_t)lroundf(sinf(ang) * 420.0f);
    }
    out_pos[0] = base_x;
    out_pos[1] = base_y;
    out_pos[2] = base_z;
    if (out_yaw != NULL) {
        *out_yaw = (slot & 1) ? 180.0f : 0.0f;
    }
}

static void init_ctf_flags_if_needed(ow_sim *sim)
{
    uint32_t vi;
    int found0 = 0, found1 = 0;
    if (sim == NULL || sim->mp_mode != OW_MP_MODE_CTF) return;
    if (sim->ctf_flags[0].active && sim->ctf_flags[1].active) return;

    if (sim->has_dpc) {
        for (vi = 0u; vi < sim->dpc.volume_count; vi++) {
            const ow_dpc_volume *vol = &sim->dpc.volumes[vi];
            const int32_t *at = sim->dpc.raw_data != NULL ? vol->place : vol->origin;
            if (vol->special_id == 0xC21u) {
                sim->ctf_flags[0].home_pos[0] = at[0];
                sim->ctf_flags[0].home_pos[1] = at[1];
                sim->ctf_flags[0].home_pos[2] = at[2];
                found0 = 1;
            } else if (vol->special_id == 0xC22u) {
                sim->ctf_flags[1].home_pos[0] = at[0];
                sim->ctf_flags[1].home_pos[1] = at[1];
                sim->ctf_flags[1].home_pos[2] = at[2];
                found1 = 1;
            }
        }
    }
    if (!found0) {
        sim->ctf_flags[0].home_pos[0] = sim->player.pos[0];
        sim->ctf_flags[0].home_pos[1] = sim->player.pos[1] - 600;
        sim->ctf_flags[0].home_pos[2] = sim->player.pos[2];
    }
    if (!found1) {
        sim->ctf_flags[1].home_pos[0] = sim->player.pos[0];
        sim->ctf_flags[1].home_pos[1] = sim->player.pos[1] + 600;
        sim->ctf_flags[1].home_pos[2] = sim->player.pos[2];
    }
    for (vi = 0u; vi < OW_SIM_MAX_CTF_FLAGS; vi++) {
        sim->ctf_flags[vi].active       = 1;
        sim->ctf_flags[vi].team         = (int32_t)vi;
        sim->ctf_flags[vi].state        = OW_FLAG_AT_BASE;
        sim->ctf_flags[vi].carrier_slot = -1;
        memcpy(sim->ctf_flags[vi].pos, sim->ctf_flags[vi].home_pos, sizeof(sim->ctf_flags[vi].pos));
        sim->ctf_flags[vi].drop_timer_ms = 0;
    }
}

static int find_slot_by_peer(const ow_net_session *sess, uint32_t peer_id)
{
    uint32_t i;
    if (peer_id == OW_NET_PEER_NONE) return -1;
    for (i = 0u; i < OW_SIM_MAX_PLAYERS; i++) {
        if (sess->slot_peer_ids[i] == peer_id) return (int)i;
    }
    return -1;
}

static int alloc_slot_for_peer(ow_net_session *sess, ow_sim *sim, uint32_t peer_id)
{
    uint32_t i;
    int existing = find_slot_by_peer(sess, peer_id);
    if (existing >= 0) return existing;
    for (i = 1u; i < sess->max_players && i < OW_SIM_MAX_PLAYERS; i++) {
        if (sess->slot_peer_ids[i] == OW_NET_PEER_NONE &&
            (sim == NULL || !sim->players[i].active)) {
            sess->slot_peer_ids[i] = peer_id;
            sess->slot_has_input[i] = 0;
            sess->slot_last_input_seq[i] = 0u;
            sess->slot_welcomed[i] = 0u;
            sess->slot_spawned[i] = 0u;
            sess->slot_was_alive[i] = 0u;
            sess->slot_has_pending_loadout[i] = 0u;
            memset(&sess->slot_pending_loadout[i], 0, sizeof(sess->slot_pending_loadout[i]));
            sess->slot_has_hello_ts[i] = 0u;
            sess->slot_last_hello_ms[i] = 0u;
            sess->slot_has_loadout_ts[i] = 0u;
            sess->slot_last_loadout_ms[i] = 0u;
            sess->slot_chat_last_ms[i] = sess->host_elapsed_ms;
            sess->slot_chat_tokens[i] = 3u;
            return (int)i;
        }
    }
    return -1;
}

/* 0x46773D changes motion independently of the pilot's movement.
 * The upper half of the OWP2 state byte was unused. A zero keeps
 * the velocity fallback for peers that do not send a motion. */
static uint8_t snapshot_player_state(const ow_sim_remote_player *rp)
{
    const ow_body_state *body = &rp->combat.body;
    uint32_t motion = 0;
    if (body->posture_rate > 0 && body->posture < 14u)
        motion = body->posture == 11u && body->jet_active ? 15u : (uint32_t)body->posture + 1u;
    return (uint8_t)((rp->grounded ? 1u : 0u) |
                     (rp->combat.glider_active ? 2u : 0u) |
                     (rp->combat.cloak_ticks > 0 ? 4u : 0u) |
                     (rp->combat.sensor_shield_ticks > 0 ? 8u : 0u) |
                     (motion << 4));
}

static void cache_players_from_sim(ow_net_session *sess, const ow_sim *sim)
{
    uint32_t i;
    uint32_t active_n = 0u;
    if (sess == NULL || sim == NULL) return;
    for (i = 0u; i < OW_SIM_MAX_PLAYERS; i++) {
        const ow_sim_remote_player *rp = &sim->players[i];
        ow_msg_player_snap *dst = &sess->cached_players[i];
        memset(dst, 0, sizeof(*dst));
        if (!rp->active) {
            sess->cached_callsigns[i][0] = '\0';
            continue;
        }
        active_n++;
        dst->active        = 1u;
        dst->alive         = rp->alive ? 1u : 0u;
        dst->team          = (uint8_t)(rp->combat.team & 1);
        dst->suit_class    = (uint8_t)((rp->combat.suit_class >= 0 && rp->combat.suit_class <= 4)
                                       ? rp->combat.suit_class : 1);
        dst->pos[0]        = rp->pos[0];
        dst->pos[1]        = rp->pos[1];
        dst->pos[2]        = rp->pos[2];
        dst->vel[0]        = clamp_i16(clamp_f64_to_i32((double)rp->vel[0]));
        dst->vel[1]        = clamp_i16(clamp_f64_to_i32((double)rp->vel[1]));
        dst->vel[2]        = clamp_i16(clamp_f64_to_i32((double)rp->vel[2]));
        dst->yaw_cdeg      = clamp_i16(clamp_f64_to_i32((double)norm_deg(rp->yaw_deg) * 100.0));
        dst->pitch_cdeg    = clamp_i16(clamp_f64_to_i32((double)rp->pitch_deg * 100.0));
        dst->hp            = clamp_i16(rp->hp);
        dst->armor         = clamp_i16(rp->armor);
        dst->jet_fuel      = clamp_i16(rp->jet_fuel);
        dst->active_weapon = (uint8_t)((rp->combat.active_weapon_slot >= 0 &&
                                        rp->combat.active_weapon_slot < (int32_t)OW_SIM_MAX_WEAPON_SLOTS)
                                       ? rp->combat.active_weapon_slot : 0);
        dst->state_bits    = snapshot_player_state(rp);
        dst->score         = clamp_i16(rp->combat.score);
        dst->kills         = clamp_i16(rp->combat.kills);
        dst->deaths        = clamp_i16(rp->combat.deaths);
        copy_str(sess->cached_callsigns[i], sizeof(sess->cached_callsigns[i]), rp->callsign);
    }
#if !defined(__EMSCRIPTEN__)
    if (sess->relay_mtx_init) {
        ow_smtx_lock(&sess->relay_mtx);
        sess->relay_cur_players = (active_n > 0u) ? active_n : 1u;
        ow_smtx_unlock(&sess->relay_mtx);
    }
#else
    (void)active_n;
#endif
}

static void build_snapshot_from_sim(const ow_sim *sim, ow_msg_world_snapshot *snap)
{
    uint32_t i;
    uint8_t pcount = 0u;
    uint8_t prcount = 0u;

    memset(snap, 0, sizeof(*snap));
    if (sim == NULL) return;

    snap->tick           = sim->tick;
    snap->mp_mode        = sim->mp_mode;
    snap->match_over     = sim->mp_match_over ? 1u : 0u;
    snap->team_scores[0] = sim->mp_team_scores[0];
    snap->team_scores[1] = sim->mp_team_scores[1];

    for (i = 0u; i < OW_SIM_MAX_PLAYERS; i++) {
        const ow_sim_remote_player *rp = &sim->players[i];
        ow_msg_player_snap *ps = &snap->players[i];
        if (!rp->active) continue;
        pcount++;
        ps->active        = 1u;
        ps->alive         = rp->alive ? 1u : 0u;
        ps->team          = (uint8_t)(rp->combat.team & 1);
        ps->suit_class    = (uint8_t)((rp->combat.suit_class >= 0 && rp->combat.suit_class <= 4)
                                      ? rp->combat.suit_class : 1);
        ps->pos[0]        = rp->pos[0];
        ps->pos[1]        = rp->pos[1];
        ps->pos[2]        = rp->pos[2];
        ps->vel[0]        = clamp_i16(clamp_f64_to_i32((double)rp->vel[0]));
        ps->vel[1]        = clamp_i16(clamp_f64_to_i32((double)rp->vel[1]));
        ps->vel[2]        = clamp_i16(clamp_f64_to_i32((double)rp->vel[2]));
        ps->yaw_cdeg      = clamp_i16(clamp_f64_to_i32((double)norm_deg(rp->yaw_deg) * 100.0));
        ps->pitch_cdeg    = clamp_i16(clamp_f64_to_i32((double)rp->pitch_deg * 100.0));
        ps->hp            = clamp_i16(rp->hp);
        ps->armor         = clamp_i16(rp->armor);
        ps->jet_fuel      = clamp_i16(rp->jet_fuel);
        ps->active_weapon = (uint8_t)((rp->combat.active_weapon_slot >= 0 &&
                                       rp->combat.active_weapon_slot < (int32_t)OW_SIM_MAX_WEAPON_SLOTS)
                                      ? rp->combat.active_weapon_slot : 0);
        ps->state_bits    = snapshot_player_state(rp);
        ps->score         = clamp_i16(rp->combat.score);
        ps->kills         = clamp_i16(rp->combat.kills);
        ps->deaths        = clamp_i16(rp->combat.deaths);
    }
    snap->player_count = pcount;

    /* the shots in the air before the mines on the ground: there may be more
     * than a snapshot holds */
    for (i = 0u; i < 2u * OW_SIM_MAX_PROJECTILES && prcount < OW_NET_MAX_SNAP_PROJS; i++) {
        const ow_sim_projectile *pr = &sim->projectiles[i % OW_SIM_MAX_PROJECTILES];
        ow_msg_proj_snap *dst;
        if (!pr->active || (pr->move.rests != 0) != (i >= OW_SIM_MAX_PROJECTILES)) continue;
        dst = &snap->projectiles[prcount++];
        dst->active     = 1u;
        dst->weapon_id  = (uint8_t)(pr->weapon_id & 0xFF);
        dst->owner_slot = (uint8_t)((pr->owner_player_slot >= 0 &&
                                     pr->owner_player_slot < (int32_t)OW_SIM_MAX_PLAYERS)
                                    ? pr->owner_player_slot : 0xFF);
        dst->flags      = (uint8_t)(pr->move.rests ? 1u : 0u);
        dst->pos[0]     = pr->pos[0];
        dst->pos[1]     = pr->pos[1];
        dst->pos[2]     = pr->pos[2];
        dst->vel[0]     = clamp_i16((int32_t)lroundf(pr->move.vel[0]));
        dst->vel[1]     = clamp_i16((int32_t)lroundf(pr->move.vel[1]));
        dst->vel[2]     = clamp_i16((int32_t)lroundf(pr->move.vel[2]));
    }
    snap->proj_count = prcount;

    for (i = 0u; i < OW_SIM_MAX_CTF_FLAGS; i++) {
        snap->ctf_flags[i] = sim->ctf_flags[i];
    }
}

static void host_broadcast_scores(ow_net_session *sess, const ow_sim *sim)
{
    uint8_t pkt[256];
    size_t plen = 0u;
    int16_t ps[OW_SIM_MAX_PLAYERS];
    int16_t pk[OW_SIM_MAX_PLAYERS];
    int16_t pd[OW_SIM_MAX_PLAYERS];
    uint32_t i;

    if (sess == NULL || sim == NULL || sess->transport == NULL) return;
    for (i = 0u; i < OW_SIM_MAX_PLAYERS; i++) {
        ps[i] = clamp_i16(sim->players[i].combat.score);
        pk[i] = clamp_i16(sim->players[i].combat.kills);
        pd[i] = clamp_i16(sim->players[i].combat.deaths);
    }
    if (ow_net_proto_pack_score_sync(sim->mp_team_scores, ps, pk, pd,
                                     ++sess->rel_seq, pkt, sizeof(pkt), &plen) == 0) {
        (void)ow_net_send(sess->transport, OW_NET_PEER_BROADCAST, pkt, (uint32_t)plen, 1);
    }
}

static void host_broadcast_flag_event(ow_net_session *sess, int32_t flag_team,
                                      int32_t actor_slot, int32_t kind, const int32_t pos[3])
{
    ow_msg_flag_event ev;
    uint8_t pkt[128];
    size_t plen = 0u;
    if (sess == NULL || sess->transport == NULL) return;
    memset(&ev, 0, sizeof(ev));
    ev.flag_team  = flag_team;
    ev.actor_slot = actor_slot;
    ev.event_kind = kind;
    ev.pos[0]     = pos[0];
    ev.pos[1]     = pos[1];
    ev.pos[2]     = pos[2];
    if (ow_net_proto_pack_flag(&ev, ++sess->rel_seq, pkt, sizeof(pkt), &plen) == 0) {
        (void)ow_net_send(sess->transport, OW_NET_PEER_BROADCAST, pkt, (uint32_t)plen, 1);
    }
}

int ow_net_session_host_apply_damage(ow_net_session *sess, ow_sim *sim,
                                     int32_t attacker_slot, int32_t victim_slot,
                                     int32_t raw_dmg, int32_t min_dmg, int32_t weapon_id,
                                     const float dir[3])
{
    ow_sim_remote_player *vp;
    ow_msg_damage_event dev;
    uint8_t pkt[128];
    size_t plen = 0u;
    int was_alive;
    float d[3] = { 0.0f, 0.0f, 0.0f };

    if (sess == NULL || sim == NULL || sess->role != OW_NET_ROLE_HOST) return -1;
    if (victim_slot < 0 || (uint32_t)victim_slot >= OW_SIM_MAX_PLAYERS) return -1;
    vp = &sim->players[victim_slot];
    if (!vp->active || !vp->alive) return 0;

    if (dir != NULL) {
        d[0] = dir[0]; d[1] = dir[1]; d[2] = dir[2];
    }
    was_alive = vp->alive;

    if (ow_weapon_get(0) != NULL) {
        (void)ow_combat_apply_player_hit(sim, victim_slot, raw_dmg, min_dmg,
                                         attacker_slot, d[0], d[1], d[2]);
    } else {
        /* Exact Outwars retail armor absorption formula (mission.c:7991-8247) */
        int32_t armor_loss = (raw_dmg + 3) / 5;
        int32_t eff = raw_dmg - vp->armor;
        if (eff < min_dmg) eff = min_dmg;
        if (eff < 0) eff = 0;
        vp->armor -= armor_loss;
        if (vp->armor < 0) vp->armor = 0;
        vp->hp -= eff;
        if (eff >= OW_COMBAT_HEAVY_HIT_THRESH) {
            vp->vel[2] += (float)OW_COMBAT_HEAVY_HIT_VZ;
        }
        if (vp->hp <= 0) {
            vp->hp    = 0;
            vp->alive = 0;
            vp->combat.deaths++;
            if (attacker_slot >= 0 && (uint32_t)attacker_slot < OW_SIM_MAX_PLAYERS &&
                attacker_slot != victim_slot) {
                sim->players[attacker_slot].combat.kills++;
                sim->players[attacker_slot].combat.score++;
            }
        }
    }
    if (victim_slot == sim->local_player_slot || attacker_slot == sim->local_player_slot) {
        ow_sim_sync_slot_to_local_player(sim);
    }

    memset(&dev, 0, sizeof(dev));
    dev.attacker_slot = attacker_slot;
    dev.victim_slot   = victim_slot;
    dev.raw_dmg       = raw_dmg;
    dev.min_dmg       = min_dmg;
    dev.weapon_id     = weapon_id;
    dev.dir[0]        = d[0];
    dev.dir[1]        = d[1];
    dev.dir[2]        = d[2];
    if (ow_net_proto_pack_damage(&dev, ++sess->rel_seq, pkt, sizeof(pkt), &plen) == 0 &&
        sess->transport != NULL) {
        (void)ow_net_send(sess->transport, OW_NET_PEER_BROADCAST, pkt, (uint32_t)plen, 1);
    }

    if (was_alive && !vp->alive) {
        ow_msg_kill_event kev;
        uint32_t fi;
        memset(&kev, 0, sizeof(kev));
        kev.killer_slot   = attacker_slot;
        kev.victim_slot   = victim_slot;
        kev.weapon_id     = weapon_id;
        kev.killer_score  = (attacker_slot >= 0 && (uint32_t)attacker_slot < OW_SIM_MAX_PLAYERS)
                          ? sim->players[attacker_slot].combat.score : 0;
        kev.victim_deaths = vp->combat.deaths;
        if (ow_net_proto_pack_kill(&kev, ++sess->rel_seq, pkt, sizeof(pkt), &plen) == 0 &&
            sess->transport != NULL) {
            (void)ow_net_send(sess->transport, OW_NET_PEER_BROADCAST, pkt, (uint32_t)plen, 1);
        }
        /* Drop any CTF flag carried by the fallen player */
        for (fi = 0u; fi < OW_SIM_MAX_CTF_FLAGS; fi++) {
            if (sim->ctf_flags[fi].active &&
                sim->ctf_flags[fi].state == OW_FLAG_CARRIED &&
                sim->ctf_flags[fi].carrier_slot == victim_slot) {
                sim->ctf_flags[fi].state        = OW_FLAG_DROPPED;
                sim->ctf_flags[fi].carrier_slot = -1;
                sim->ctf_flags[fi].pos[0]       = vp->pos[0];
                sim->ctf_flags[fi].pos[1]       = vp->pos[1];
                sim->ctf_flags[fi].pos[2]       = vp->pos[2];
                sim->ctf_flags[fi].drop_timer_ms = 15000;
                vp->combat.carrying_flag_team   = -1;
                host_broadcast_flag_event(sess, (int32_t)fi, victim_slot, 1, vp->pos);
            }
        }
        host_broadcast_scores(sess, sim);

        if (sim->mp_score_limit > 0 && attacker_slot >= 0 &&
            (uint32_t)attacker_slot < OW_SIM_MAX_PLAYERS &&
            sim->players[attacker_slot].combat.score >= sim->mp_score_limit) {
            sim->mp_match_over  = 1;
            sim->mp_winner_slot = attacker_slot;
            if (ow_net_proto_pack_match_end(attacker_slot,
                                            sim->players[attacker_slot].combat.team,
                                            sim->mp_team_scores,
                                            ++sess->rel_seq, pkt, sizeof(pkt), &plen) == 0 &&
                sess->transport != NULL) {
                (void)ow_net_send(sess->transport, OW_NET_PEER_BROADCAST, pkt, (uint32_t)plen, 1);
            }
        }
    }

    sess->prev_hp[victim_slot]     = vp->hp;
    sess->prev_deaths[victim_slot] = vp->combat.deaths;
    if (!vp->alive) {
        sess->slot_was_alive[victim_slot] = 0u;
    }
    if (attacker_slot >= 0 && (uint32_t)attacker_slot < OW_SIM_MAX_PLAYERS) {
        sess->prev_kills[attacker_slot] = sim->players[attacker_slot].combat.kills;
    }
    return 0;
}

int ow_net_session_host_change_mission(ow_net_session *sess, ow_sim *sim,
                                       const char *mission, const char *custom_mis_url,
                                       uint8_t mp_mode, uint32_t seed)
{
    uint8_t pkt[512];
    size_t plen = 0u;
    if (sess == NULL || sess->role != OW_NET_ROLE_HOST || mission == NULL) return -1;
    copy_str(sess->mission, sizeof(sess->mission), mission);
    copy_str(sess->custom_mis_url, sizeof(sess->custom_mis_url),
             custom_mis_url ? custom_mis_url : "");
    sess->mp_mode = mp_mode;
    sess->seed    = seed;
    if (sim != NULL) {
        sim->mp_mode = mp_mode;
        sim->seed    = seed;
    }
    if (ow_net_proto_pack_mission_change(sess->mission, sess->custom_mis_url,
                                         mp_mode, seed, ++sess->rel_seq,
                                         pkt, sizeof(pkt), &plen) == 0 &&
        sess->transport != NULL) {
        (void)ow_net_send(sess->transport, OW_NET_PEER_BROADCAST, pkt, (uint32_t)plen, 1);
    }
    return 0;
}

/* ---------------------------------------------------------------------------
 * Host Authoritative Remote Player & CTF Simulation (when ow_combat stubbed)
 * --------------------------------------------------------------------------- */

static int32_t net_body_rand15(void *user)
{
    return (int32_t)(ow_sim_next_rand((ow_sim *)user) & 0x7FFFu);
}

static void host_step_remote_players_fallback(ow_net_session *sess, ow_sim *sim, uint32_t dt_ms)
{
    uint32_t s;

    for (s = 1u; s < OW_SIM_MAX_PLAYERS; s++) {
        ow_sim_remote_player *rp = &sim->players[s];
        ow_body_tick_events bev;
        uint64_t acts;
        float yaw_rad, fx, fy;

        if (!rp->active || !rp->alive) continue;
        acts = rp->last_input.actions;

        if (!rp->combat.body.initialized) {
            int16_t ang[3] = { 0, 0, ow_body_mis_deg_to_ow((int32_t)rp->yaw_deg) };
            ow_body_init_for_suit(&rp->combat.body, rp->combat.suit_class, rp->pos, ang, 0);
        }

        ow_body_control_tick(&rp->combat.body,
                             rp->pos,
                             &rp->jet_fuel,
                             340,
                             rp->jets_enabled,
                             0,
                             acts,
                             rp->last_input.mouse_dx,
                             rp->last_input.mouse_dy,
                             0,
                             &sim->clock,
                             sim->has_dpc ? &sim->dpc : NULL,
                             sim->ramps.loaded ? &sim->ramps : NULL,
                             net_body_rand15, sim, NULL,
                             &bev);
        rp->yaw_deg   = (float)rp->combat.body.angles[2] * (360.0f / 4096.0f);
        rp->pitch_deg = -(float)rp->combat.body.angles[0] * (360.0f / 4096.0f);
        rp->roll_deg  = (float)rp->combat.body.angles[1] * (360.0f / 4096.0f);
        rp->vel[0]    = (float)rp->combat.body.vel[0];
        rp->vel[1]    = (float)rp->combat.body.vel[1];
        rp->vel[2]    = (float)rp->combat.body.vel[2];
        rp->grounded  = (rp->combat.body.airborne == 0u) ? 1 : 0;

        yaw_rad = rp->yaw_deg * (OW_PI_F / 180.0f);
        fx = sinf(yaw_rad);
        fy = cosf(yaw_rad);

        /* Weapon firing cooldown */
        if (rp->fire_cooldown_ms > 0) {
            rp->fire_cooldown_ms -= (int32_t)dt_ms;
            if (rp->fire_cooldown_ms < 0) rp->fire_cooldown_ms = 0;
        }
        if (rp->fire_cooldown_ms == 0 && (acts & OW_SIM_ACT_FIRE_PRIMARY) != 0u) {
            uint32_t pi;
            for (pi = 0u; pi < OW_SIM_MAX_PROJECTILES; pi++) {
                if (!sim->projectiles[pi].active) {
                    ow_sim_projectile *pr = &sim->projectiles[pi];
                    memset(pr, 0, sizeof(*pr));
                    pr->active            = 1;
                    pr->owner_unit        = -1;
                    pr->owner_player_slot = (int32_t)s;
                    pr->weapon_id         = rp->combat.active_weapon_slot;
                    pr->damage            = 25;
                    pr->min_damage        = 10;
                    pr->ttl_ms            = 1800;
                    pr->pos[0]            = rp->pos[0];
                    pr->pos[1]            = rp->pos[1];
                    pr->pos[2]            = sat_add_i32(rp->pos[2], 96);
                    pr->move.vel[0]       = fx * 3200.0f;
                    pr->move.vel[1]       = fy * 3200.0f;
                    pr->move.vel[2]       = 0.0f;
                    rp->fire_cooldown_ms  = 250;
                    break;
                }
            }
        }
    }

    /* Check player-vs-player projectile hits */
    for (s = 0u; s < OW_SIM_MAX_PROJECTILES; s++) {
        ow_sim_projectile *pr = &sim->projectiles[s];
        uint32_t v;
        if (!pr->active || pr->owner_player_slot < 0) continue;
        for (v = 0u; v < OW_SIM_MAX_PLAYERS; v++) {
            const ow_sim_remote_player *vp = &sim->players[v];
            if ((int32_t)v == pr->owner_player_slot || !vp->active || !vp->alive) continue;
            if (dist_3d_i32(pr->pos, vp->pos) < 280) {
                float dir[3] = { pr->move.vel[0], pr->move.vel[1], pr->move.vel[2] };
                int32_t raw = (pr->damage > 0) ? pr->damage : 20;
                int32_t min_d = (pr->min_damage > 0) ? pr->min_damage : 8;
                pr->active = 0;
                (void)ow_net_session_host_apply_damage(sess, sim, pr->owner_player_slot,
                                                       (int32_t)v, raw, min_d,
                                                       pr->weapon_id, dir);
                break;
            }
        }
    }

    /* CTF flag pickup / drop / return / capture rules */
    if (sim->mp_mode == OW_MP_MODE_CTF) {
        uint32_t fi;
        for (fi = 0u; fi < OW_SIM_MAX_CTF_FLAGS; fi++) {
            ow_flag_state *fl = &sim->ctf_flags[fi];
            if (!fl->active) continue;

            if (fl->state == OW_FLAG_CARRIED) {
                int32_t cs = fl->carrier_slot;
                if (cs < 0 || (uint32_t)cs >= OW_SIM_MAX_PLAYERS ||
                    !sim->players[cs].active || !sim->players[cs].alive) {
                    fl->state         = OW_FLAG_DROPPED;
                    fl->carrier_slot  = -1;
                    fl->drop_timer_ms = 15000;
                    host_broadcast_flag_event(sess, (int32_t)fi, cs, 1, fl->pos);
                } else {
                    int32_t own_team = sim->players[cs].combat.team & 1;
                    fl->pos[0] = sim->players[cs].pos[0];
                    fl->pos[1] = sim->players[cs].pos[1];
                    fl->pos[2] = sim->players[cs].pos[2];
                    if (own_team != fl->team &&
                        sim->ctf_flags[own_team].active &&
                        sim->ctf_flags[own_team].state == OW_FLAG_AT_BASE &&
                        dist_3d_i32(sim->players[cs].pos, sim->ctf_flags[own_team].home_pos) <= 500) {
                        /* Flag Capture! (+10 team + carrier score) */
                        fl->state        = OW_FLAG_AT_BASE;
                        fl->carrier_slot = -1;
                        memcpy(fl->pos, fl->home_pos, sizeof(fl->pos));
                        sim->players[cs].combat.carrying_flag_team = -1;
                        sim->players[cs].combat.score += 10;
                        sim->mp_team_scores[own_team] += 10;
                        if (cs == sim->local_player_slot) {
                            ow_sim_sync_slot_to_local_player(sim);
                        }
                        host_broadcast_flag_event(sess, (int32_t)fi, cs, 2,
                                                  sim->ctf_flags[own_team].home_pos);
                        host_broadcast_scores(sess, sim);
                    }
                }
            } else {
                if (fl->state == OW_FLAG_DROPPED && fl->drop_timer_ms > 0) {
                    fl->drop_timer_ms -= (int32_t)dt_ms;
                    if (fl->drop_timer_ms <= 0) {
                        fl->state = OW_FLAG_AT_BASE;
                        memcpy(fl->pos, fl->home_pos, sizeof(fl->pos));
                        host_broadcast_flag_event(sess, (int32_t)fi, -1, 3, fl->home_pos);
                    }
                }
                for (s = 0u; s < OW_SIM_MAX_PLAYERS; s++) {
                    ow_sim_remote_player *rp = &sim->players[s];
                    int32_t pteam;
                    if (!rp->active || !rp->alive) continue;
                    if (dist_3d_i32(rp->pos, fl->pos) > 400) continue;
                    pteam = rp->combat.team & 1;
                    if (pteam != fl->team) {
                        /* Enemy takes flag */
                        fl->state        = OW_FLAG_CARRIED;
                        fl->carrier_slot = (int32_t)s;
                        rp->combat.carrying_flag_team = fl->team;
                        if ((int32_t)s == sim->local_player_slot) {
                            ow_sim_sync_slot_to_local_player(sim);
                        }
                        host_broadcast_flag_event(sess, (int32_t)fi, (int32_t)s, 0, fl->pos);
                        break;
                    } else if (fl->state == OW_FLAG_DROPPED) {
                        /* Friendly returns dropped flag */
                        fl->state = OW_FLAG_AT_BASE;
                        memcpy(fl->pos, fl->home_pos, sizeof(fl->pos));
                        host_broadcast_flag_event(sess, (int32_t)fi, (int32_t)s, 3, fl->home_pos);
                        break;
                    }
                }
            }
        }
    }
}

/* When Wave 2 ow_combat is linked, detect state transitions and broadcast reliable OWP2 events. */
static void host_sync_combat_deltas(ow_net_session *sess, const ow_sim *sim)
{
    uint32_t i;
    int score_changed = 0;

    for (i = 0u; i < OW_SIM_MAX_PLAYERS; i++) {
        const ow_sim_remote_player *rp = &sim->players[i];
        if (!rp->active) continue;
        if (rp->hp < sess->prev_hp[i]) {
            ow_msg_damage_event dev;
            uint8_t pkt[128];
            size_t plen = 0u;
            memset(&dev, 0, sizeof(dev));
            dev.attacker_slot = -1;
            dev.victim_slot   = (int32_t)i;
            dev.raw_dmg       = sess->prev_hp[i] - rp->hp;
            dev.min_dmg       = dev.raw_dmg;
            dev.weapon_id     = 0;
            if (ow_net_proto_pack_damage(&dev, ++sess->rel_seq, pkt, sizeof(pkt), &plen) == 0) {
                (void)ow_net_send(sess->transport, OW_NET_PEER_BROADCAST, pkt, (uint32_t)plen, 1);
            }
        }
        if (rp->combat.deaths > sess->prev_deaths[i]) {
            ow_msg_kill_event kev;
            uint8_t pkt[128];
            size_t plen = 0u;
            memset(&kev, 0, sizeof(kev));
            kev.killer_slot   = -1;
            kev.victim_slot   = (int32_t)i;
            kev.victim_deaths = rp->combat.deaths;
            if (ow_net_proto_pack_kill(&kev, ++sess->rel_seq, pkt, sizeof(pkt), &plen) == 0) {
                (void)ow_net_send(sess->transport, OW_NET_PEER_BROADCAST, pkt, (uint32_t)plen, 1);
            }
            score_changed = 1;
        }
        if (rp->combat.kills != sess->prev_kills[i]) {
            score_changed = 1;
        }
        sess->prev_hp[i]     = rp->hp;
        sess->prev_kills[i]  = rp->combat.kills;
        sess->prev_deaths[i] = rp->combat.deaths;
    }

    for (i = 0u; i < OW_SIM_MAX_CTF_FLAGS; i++) {
        if (sim->ctf_flags[i].active && sim->ctf_flags[i].state != sess->prev_flag_state[i]) {
            int32_t kind = (sim->ctf_flags[i].state == OW_FLAG_CARRIED) ? 0
                         : (sim->ctf_flags[i].state == OW_FLAG_DROPPED) ? 1 : 3;
            host_broadcast_flag_event(sess, (int32_t)i, sim->ctf_flags[i].carrier_slot,
                                      kind, sim->ctf_flags[i].pos);
            sess->prev_flag_state[i] = sim->ctf_flags[i].state;
        }
    }

    if (sim->mp_team_scores[0] != sess->prev_team_scores[0] ||
        sim->mp_team_scores[1] != sess->prev_team_scores[1]) {
        sess->prev_team_scores[0] = sim->mp_team_scores[0];
        sess->prev_team_scores[1] = sim->mp_team_scores[1];
        score_changed = 1;
    }
    if (score_changed) {
        host_broadcast_scores(sess, sim);
    }
    if (sim->mp_match_over && !sess->prev_match_over) {
        uint8_t pkt[128];
        size_t plen = 0u;
        int32_t wteam = (sim->mp_team_scores[1] > sim->mp_team_scores[0]) ? 1 : 0;
        sess->prev_match_over = 1;
        if (ow_net_proto_pack_match_end(sim->mp_winner_slot, wteam, sim->mp_team_scores,
                                        ++sess->rel_seq, pkt, sizeof(pkt), &plen) == 0) {
            (void)ow_net_send(sess->transport, OW_NET_PEER_BROADCAST, pkt, (uint32_t)plen, 1);
        }
    }
}

/* ---------------------------------------------------------------------------
 * Host Packet Dispatch
 * --------------------------------------------------------------------------- */

static void host_send_spawn_and_loadout(ow_net_session *sess, const ow_sim *sim,
                                        uint32_t dst_peer, int32_t slot)
{
    const ow_sim_remote_player *rp;
    ow_msg_loadout lo;
    uint8_t pkt[256];
    size_t plen = 0u;

    if (sess == NULL || sim == NULL || sess->transport == NULL) return;
    if (slot < 0 || (uint32_t)slot >= OW_SIM_MAX_PLAYERS) return;
    rp = &sim->players[slot];
    if (!rp->active) return;

    if (ow_net_proto_pack_spawn(slot, rp->pos, rp->yaw_deg, rp->hp, rp->armor,
                                rp->combat.suit_class, ++sess->rel_seq,
                                pkt, sizeof(pkt), &plen) == 0) {
        (void)ow_net_send(sess->transport, dst_peer, pkt, (uint32_t)plen, 1);
    }

    memset(&lo, 0, sizeof(lo));
    lo.player_slot = slot;
    lo.suit_class  = rp->combat.suit_class;
    lo.gender      = rp->combat.gender;
    lo.team        = rp->combat.team & 1;
    pack_combat_loadout_indices(&rp->combat, lo.weapons);
    if (ow_net_proto_pack_loadout(&lo, ++sess->rel_seq, pkt, sizeof(pkt), &plen) == 0) {
        (void)ow_net_send(sess->transport, dst_peer, pkt, (uint32_t)plen, 1);
    }
}

static void host_handle_packet(ow_net_session *sess, ow_sim *sim, uint32_t peer_id,
                               const uint8_t *data, uint32_t len)
{
    ow_net_hdr hdr;
    if (ow_net_proto_peek_header(data, (size_t)len, &hdr) != 0) {
        return; /* Ignore non-OWP2 or corrupt frames safely */
    }

    switch ((ow_net_msg_type)hdr.msg_type) {
    case OW_MSG_HELLO: {
        ow_msg_hello hello;
        ow_msg_welcome wel;
        ow_msg_world_snapshot snap;
        uint8_t pkt[2048];
        size_t plen = 0u;
        int slot;
        int is_new;
        uint32_t k;

        if (peer_id == OW_NET_PEER_NONE || peer_id == OW_NET_PEER_HOST) return;
        if (ow_net_proto_unpack_hello(data, (size_t)len, &hello, NULL) != 0) return;
        if (hello.proto_ver != OW_NET_PROTO_VERSION) {
            return; /* Reject mismatched OWP2 protocol version */
        }
        sanitize_printable_text(hello.callsign);

        slot = alloc_slot_for_peer(sess, sim, peer_id);
        if (slot < 1 || (uint32_t)slot >= OW_SIM_MAX_PLAYERS) return;

        is_new = !sess->slot_welcomed[slot];
        if (!is_new && sess->slot_has_hello_ts[slot] &&
            sess->host_elapsed_ms - sess->slot_last_hello_ms[slot] < 1000u) {
            return; /* Rate-limit duplicate HELLO reflection spam */
        }
        sess->slot_welcomed[slot]     = 1u;
        sess->slot_has_hello_ts[slot] = 1u;
        sess->slot_last_hello_ms[slot] = sess->host_elapsed_ms;
        sanitize_hello_loadout(sim, &hello);

        if (is_new && sim != NULL) {
            ow_sim_remote_player *rp = &sim->players[slot];
            int32_t spos[3];
            float syaw = 0.0f;
            memset(rp, 0, sizeof(*rp));
            rp->active     = 1;
            rp->peer_id    = peer_id;
            rp->alive      = 1;
            rp->grounded   = 1;
            rp->jets_enabled = 1;
            rp->hp         = (sim->player.max_hp > 0) ? sim->player.max_hp : 50;
            rp->max_hp     = rp->hp;
            rp->armor      = (sim->player.max_armor > 0) ? sim->player.max_armor : 25;
            rp->max_armor  = rp->armor;
            rp->jet_fuel   = 340;
            copy_str(rp->callsign, sizeof(rp->callsign),
                     hello.callsign[0] ? hello.callsign : "Guest");
            compute_spawn_pos(sim, slot, spos, &syaw);
            rp->pos[0]  = spos[0];
            rp->pos[1]  = spos[1];
            rp->pos[2]  = spos[2];
            rp->yaw_deg = norm_deg(syaw);
            rp->combat.suit_class = hello.suit_class;
            rp->combat.gender     = hello.gender;
            rp->combat.team       = slot & 1;
            rp->combat.carrying_flag_team = -1;
            ow_combat_apply_suit_loadout(sim, slot, hello.suit_class, hello.gender, hello.weapons);
            sess->slot_spawned[slot]             = 1u;
            sess->slot_was_alive[slot]           = 1u;
            sess->slot_has_pending_loadout[slot] = 0u;
            sess->prev_hp[slot]                  = rp->hp;
            sess->prev_kills[slot]               = rp->combat.kills;
            sess->prev_deaths[slot]              = rp->combat.deaths;
        }

        /* Send WELCOME reliably to the joining peer (safe on duplicate HELLO retry) */
        memset(&wel, 0, sizeof(wel));
        wel.assigned_slot = slot;
        wel.seed          = sess->seed;
        wel.mp_mode       = (sim != NULL) ? sim->mp_mode : sess->mp_mode;
        copy_str(wel.mission, sizeof(wel.mission),
                 sess->mission[0] ? sess->mission : (sim != NULL ? sim->mission_name : ""));
        copy_str(wel.custom_mis_url, sizeof(wel.custom_mis_url), sess->custom_mis_url);
        if (ow_net_proto_pack_welcome(&wel, ++sess->rel_seq, pkt, sizeof(pkt), &plen) == 0) {
            (void)ow_net_send(sess->transport, peer_id, pkt, (uint32_t)plen, 1);
        }

        if (sim != NULL) {
            if (is_new) {
                /* Announce the new player to everyone and send all existing players to the new peer */
                host_send_spawn_and_loadout(sess, sim, OW_NET_PEER_BROADCAST, slot);
                for (k = 0u; k < OW_SIM_MAX_PLAYERS; k++) {
                    if ((int)k != slot && sim->players[k].active) {
                        host_send_spawn_and_loadout(sess, sim, peer_id, (int32_t)k);
                    }
                }
            }

            /* Push immediate world snapshot so client syncs right away */
            ow_sim_sync_local_player_to_slot(sim);
            build_snapshot_from_sim(sim, &snap);
            if (ow_net_proto_pack_snapshot(&snap, ++sess->snap_seq, pkt, sizeof(pkt), &plen) == 0) {
                (void)ow_net_send(sess->transport, peer_id, pkt, (uint32_t)plen, 0);
                sess->snapshots_tx++;
            }
            cache_players_from_sim(sess, sim);
        }
        break;
    }

    case OW_MSG_LOADOUT: {
        ow_msg_loadout lo;
        uint8_t pkt[128];
        size_t plen = 0u;
        int slot = find_slot_by_peer(sess, peer_id);
        int32_t new_team;
        if (sim == NULL || slot < 1 || !sess->slot_welcomed[slot] ||
            ow_net_proto_unpack_loadout(data, (size_t)len, &lo, NULL) != 0) return;
        if (sess->slot_has_loadout_ts[slot] &&
            sess->host_elapsed_ms - sess->slot_last_loadout_ms[slot] < 500u) {
            return; /* Rate-limit loadout requests */
        }
        if (!validate_loadout_rules(sim, lo.suit_class, lo.gender, lo.weapons)) {
            return; /* Reject invalid suit/weapon indices or tech-level violations */
        }
        lo.player_slot = slot; /* Enforce sender slot */
        new_team = lo.team & 1;
        lo.team = new_team;
        /* Disallow loadout / team change while carrying CTF flag, Cyball, or Outball */
        if (slot_is_carrying_objective(sim, slot)) {
            return;
        }
        sess->slot_has_loadout_ts[slot]  = 1u;
        sess->slot_last_loadout_ms[slot] = sess->host_elapsed_ms;

        if (sess->slot_spawned[slot]) {
            /* Mid-match security: NEVER heal, refill ammo, revive, or swap teams
             * immediately on OW_MSG_LOADOUT. Queue pending_loadout to apply ONLY on
             * the player's next authoritative respawn. */
            sess->slot_pending_loadout[slot]     = lo;
            sess->slot_has_pending_loadout[slot] = 1u;
            return;
        }

        sim->players[slot].combat.team = new_team;
        ow_combat_apply_suit_loadout(sim, slot, lo.suit_class, lo.gender, lo.weapons);
        if (ow_net_proto_pack_loadout(&lo, ++sess->rel_seq, pkt, sizeof(pkt), &plen) == 0) {
            (void)ow_net_send(sess->transport, OW_NET_PEER_BROADCAST, pkt, (uint32_t)plen, 1);
        }
        break;
    }

    case OW_MSG_CLIENT_INPUT: {
        ow_msg_client_input inp;
        int slot = find_slot_by_peer(sess, peer_id);
        ow_sim_remote_player *rp;
        if (sim == NULL || slot < 1 || !sess->slot_welcomed[slot] ||
            ow_net_proto_unpack_input(data, (size_t)len, &inp) != 0) return;
        if (sess->slot_has_input[slot] &&
            (int32_t)(inp.seq - sess->slot_last_input_seq[slot]) <= 0) {
            return; /* Drop stale/duplicate unreliable input */
        }
        sess->slot_has_input[slot]      = 1;
        sess->slot_last_input_seq[slot] = inp.seq;
        sess->inputs_rx++;

        rp = &sim->players[slot];
        /* His own game has turned him round, and moved his aim and himself with the mouse */
        rp->last_input.actions       = inp.actions & ~(OW_SIM_ACT_QUICK_TURN | OW_SIM_ACTS_AIM);
        rp->last_input.mouse_dx      = 0;
        rp->last_input.mouse_dy      = 0;
        rp->combat.body.aim_off[0]   = inp.aim[0];
        rp->combat.body.aim_off[2]   = inp.aim[1];
        rp->last_input_seq           = inp.seq;
        rp->yaw_deg                  = norm_deg(inp.yaw_deg);
        rp->pitch_deg                = (!isfinite(inp.pitch_deg)) ? 0.0f
                                     : ((inp.pitch_deg > 75.0f) ? 75.0f
                                     : ((inp.pitch_deg < -75.0f) ? -75.0f : inp.pitch_deg));
        rp->combat.active_weapon_slot = inp.weapon_slot;
        break;
    }

    case OW_MSG_CHAT: {
        ow_msg_chat chat;
        uint8_t pkt[512];
        size_t plen = 0u;
        int slot = find_slot_by_peer(sess, peer_id);
        uint64_t elapsed;
        if (slot < 1 || !sess->slot_welcomed[slot] ||
            ow_net_proto_unpack_chat(data, (size_t)len, &chat, NULL) != 0) return;
        sanitize_printable_text(chat.text);
        if (chat.text[0] == '\0') {
            return; /* Drop control-char-only or empty chat */
        }
        /* Per-slot token bucket: burst 3 messages, refill 1 per 500ms */
        elapsed = (sess->host_elapsed_ms >= sess->slot_chat_last_ms[slot])
                ? (sess->host_elapsed_ms - sess->slot_chat_last_ms[slot]) : 0u;
        if (elapsed >= 500u) {
            uint64_t refill = elapsed / 500u;
            if (refill >= 3u) {
                sess->slot_chat_tokens[slot] = 3u;
            } else {
                sess->slot_chat_tokens[slot] += (uint32_t)refill;
                if (sess->slot_chat_tokens[slot] > 3u) sess->slot_chat_tokens[slot] = 3u;
            }
            sess->slot_chat_last_ms[slot] = sess->host_elapsed_ms;
        }
        if (sess->slot_chat_tokens[slot] == 0u) {
            return; /* Rate-limited */
        }
        sess->slot_chat_tokens[slot]--;

        chat.sender_slot = slot;
        if (sim != NULL && sim->players[slot].callsign[0] != '\0') {
            copy_str(chat.sender, sizeof(chat.sender), sim->players[slot].callsign);
        } else {
            sanitize_printable_text(chat.sender);
        }
        sess_record_chat(sess, sim, &chat);
        /* Broadcast authoritative chat to all peers */
        if (ow_net_proto_pack_chat(&chat, ++sess->rel_seq, pkt, sizeof(pkt), &plen) == 0) {
            (void)ow_net_send(sess->transport, OW_NET_PEER_BROADCAST, pkt, (uint32_t)plen, 1);
        }
        break;
    }

    default:
        break;
    }
}

/* ---------------------------------------------------------------------------
 * Client Packet Dispatch & Smooth Interpolation
 * --------------------------------------------------------------------------- */

static void client_send_hello(ow_net_session *sess, const ow_sim *sim)
{
    ow_msg_hello hello;
    uint8_t pkt[256];
    size_t plen = 0u;

    if (sess == NULL || sess->transport == NULL) return;
    memset(&hello, 0, sizeof(hello));
    copy_str(hello.callsign, sizeof(hello.callsign),
             sess->callsign[0] ? sess->callsign : "Pilot");
    hello.suit_class = (sim != NULL && sim->player.combat.suit_class >= 0 &&
                        sim->player.combat.suit_class <= 4)
                     ? sim->player.combat.suit_class : 1;
    hello.gender     = (sim != NULL && sim->player.combat.gender) ? 1 : 0;
    pack_combat_loadout_indices((sim != NULL) ? &sim->player.combat : NULL, hello.weapons);
    hello.proto_ver  = OW_NET_PROTO_VERSION;

    if (ow_net_proto_pack_hello(&hello, ++sess->rel_seq, pkt, sizeof(pkt), &plen) == 0) {
        if (ow_net_send(sess->transport, OW_NET_PEER_HOST, pkt, (uint32_t)plen, 1) == OW_NET_OK) {
            sess->hello_sent     = 1;
            sess->hello_retry_ms = 0u;
        }
    }
}

static void client_maybe_download_custom_mission(ow_net_session *sess,
                                                 const char *mission,
                                                 const char *custom_url)
{
    char dest_name[128];
    char saved[256];

    if (sess == NULL || custom_url == NULL || custom_url[0] == '\0') return;
    if (sess->custom_missions_dir[0] == '\0') return;

    if (mission != NULL && mission[0] != '\0') {
        size_t mlen = strlen(mission);
        if (mlen >= 4u && ci_eq(mission + mlen - 4u, ".mis")) {
            copy_str(dest_name, sizeof(dest_name), mission);
        } else {
            (void)snprintf(dest_name, sizeof(dest_name), "%s.mis", mission);
        }
    } else {
        copy_str(dest_name, sizeof(dest_name), "custom.mis");
    }

#if !defined(__EMSCRIPTEN__)
    {
        const char *origin_src = sess->lobby_url[0] ? sess->lobby_url : sess->signal_url;
        char pinned_origin[256];
        int is_abs_url = 0;

        if (ow_net_http_validate_mis_name(dest_name) != OW_NET_OK ||
            ow_net_http_is_stock_mission_name(dest_name)) {
            return;
        }
        if (origin_src == NULL || origin_src[0] == '\0' ||
            ow_net_http_extract_origin(origin_src, pinned_origin, sizeof(pinned_origin)) != OW_NET_OK) {
            return; /* Fail closed when no valid lobby/signaling origin is pinned */
        }
        if (strlen(custom_url) >= 7u &&
            tolower((unsigned char)custom_url[0]) == 'h' &&
            tolower((unsigned char)custom_url[1]) == 't' &&
            tolower((unsigned char)custom_url[2]) == 't' &&
            tolower((unsigned char)custom_url[3]) == 'p' &&
            ((custom_url[4] == ':' && custom_url[5] == '/' && custom_url[6] == '/') ||
             (tolower((unsigned char)custom_url[4]) == 's' &&
              custom_url[5] == ':' && custom_url[6] == '/' && custom_url[7] == '/'))) {
            is_abs_url = 1;
        }
        if (is_abs_url) {
            if (ow_net_http_validate_pinned_mission_url(custom_url, pinned_origin, NULL, 0u) != OW_NET_OK) {
                return; /* Block off-origin / SSRF / non-/mission/<name>.mis URLs */
            }
        } else {
            if (ow_net_http_validate_mis_name(custom_url) != OW_NET_OK) {
                return;
            }
        }
    }
#endif

    saved[0] = '\0';
    if (sess->transport != NULL &&
        ow_net_download_mission(sess->transport, custom_url, dest_name,
                                saved, sizeof(saved)) == OW_NET_OK &&
        saved[0] != '\0') {
        copy_str(sess->last_downloaded_mis, sizeof(sess->last_downloaded_mis), saved);
        return;
    }
    if (sess->lobby_url[0] != '\0' &&
        ow_lobby_download_mission(sess->lobby_url,
                                  custom_url, sess->custom_missions_dir,
                                  saved, sizeof(saved)) == OW_NET_OK &&
        saved[0] != '\0') {
        copy_str(sess->last_downloaded_mis, sizeof(sess->last_downloaded_mis), saved);
    }
}

/* 0x46754C..0x4675BD. The incoming row still has the last position
 * when a remote pilot's health crosses zero. A reliable kill and the
 * following snapshot can both report the same death. */
static void client_remote_death(ow_sim *sim, int32_t slot, int32_t hp)
{
    const ow_sim_remote_player *rp = &sim->players[slot];
    if (slot == sim->local_player_slot || !rp->active || rp->hp <= 0 || hp > 0) return;
    ow_sound(sim, 0x4F, OW_SOUND_NOBODY, OW_SOUND_AS_IT_IS, rp->pos);
    (void)ow_fx_cloud_new(&sim->effects, rp->pos, 0x80, OW_CLOUD_BLAST);
}

static void client_handle_packet(ow_net_session *sess, ow_sim *sim,
                                 const uint8_t *data, uint32_t len)
{
    ow_net_hdr hdr;
    if (ow_net_proto_peek_header(data, (size_t)len, &hdr) != 0) {
        return;
    }

    switch ((ow_net_msg_type)hdr.msg_type) {
    case OW_MSG_WELCOME: {
        ow_msg_welcome wel;
        if (ow_net_proto_unpack_welcome(data, (size_t)len, &wel, NULL) != 0) return;
        sess->local_slot = wel.assigned_slot;
        sess->welcomed   = 1;
        sess->connected  = 1;
        sess->mp_mode    = wel.mp_mode;
        sess->seed       = wel.seed;
        copy_str(sess->mission, sizeof(sess->mission), wel.mission);
        copy_str(sess->custom_mis_url, sizeof(sess->custom_mis_url), wel.custom_mis_url);
        if (sim != NULL) {
            sim->local_player_slot = wel.assigned_slot;
            sim->mp_mode           = wel.mp_mode;
            sim->seed              = wel.seed;
            sim->players[wel.assigned_slot].active = 1;
            copy_str(sim->players[wel.assigned_slot].callsign,
                     sizeof(sim->players[wel.assigned_slot].callsign),
                     sess->callsign);
            ow_sim_sync_local_player_to_slot(sim);
        }
        if (wel.custom_mis_url[0] != '\0') {
            client_maybe_download_custom_mission(sess, wel.mission, wel.custom_mis_url);
        }
        break;
    }

    case OW_MSG_MISSION_CHANGE: {
        char mname[OW_NET_NAME_CAP];
        char murl[256];
        uint8_t mode = 0u;
        uint32_t seed = 1u;
        if (ow_net_proto_unpack_mission_change(data, (size_t)len,
                                               mname, sizeof(mname),
                                               murl, sizeof(murl),
                                               &mode, &seed, NULL) != 0) return;
        copy_str(sess->mission, sizeof(sess->mission), mname);
        copy_str(sess->custom_mis_url, sizeof(sess->custom_mis_url), murl);
        sess->mp_mode = mode;
        sess->seed    = seed;
        if (sim != NULL) {
            sim->mp_mode = mode;
            sim->seed    = seed;
        }
        if (murl[0] != '\0') {
            client_maybe_download_custom_mission(sess, mname, murl);
        }
        break;
    }

    case OW_MSG_LOADOUT: {
        ow_msg_loadout lo;
        if (ow_net_proto_unpack_loadout(data, (size_t)len, &lo, NULL) != 0) return;
        if (sim != NULL && lo.player_slot >= 0 && (uint32_t)lo.player_slot < OW_SIM_MAX_PLAYERS) {
            sim->players[lo.player_slot].combat.team = lo.team & 1;
            ow_combat_apply_suit_loadout(sim, lo.player_slot, lo.suit_class, lo.gender, lo.weapons);
            if (lo.player_slot == sim->local_player_slot) {
                ow_sim_sync_slot_to_local_player(sim);
            }
        }
        break;
    }

    case OW_MSG_SPAWN: {
        int32_t slot = 0, pos[3] = {0, 0, 0}, hp = 50, armor = 25, suit = 1;
        float yaw = 0.0f;
        if (ow_net_proto_unpack_spawn(data, (size_t)len, &slot, pos, &yaw,
                                      &hp, &armor, &suit, NULL) != 0) return;
        if (sim != NULL && slot >= 0 && (uint32_t)slot < OW_SIM_MAX_PLAYERS) {
            ow_sim_remote_player *rp = &sim->players[slot];
            if (rp->active && !rp->alive && hp > 0 && slot == sim->local_player_slot) {
                rp->combat.suit_class = suit;
                ow_combat_respawn_at(sim, slot, pos);
            }
            rp->active            = 1;
            rp->alive             = hp > 0;
            rp->pos[0]            = pos[0];
            rp->pos[1]            = pos[1];
            rp->pos[2]            = pos[2];
            rp->yaw_deg           = norm_deg(yaw);
            rp->hp                = hp;
            rp->max_hp            = (hp > rp->max_hp) ? hp : rp->max_hp;
            rp->armor             = armor;
            rp->max_armor         = (armor > rp->max_armor) ? armor : rp->max_armor;
            rp->combat.suit_class = suit;
            sess->interp[slot].valid = 0;
            if (slot == sim->local_player_slot) {
                ow_sim_sync_slot_to_local_player(sim);
            }
        }
        break;
    }

    case OW_MSG_WORLD_SNAPSHOT: {
        ow_msg_world_snapshot snap;
        uint32_t seq = 0u;
        uint32_t i;
        int k;
        if (ow_net_proto_unpack_snapshot(data, (size_t)len, &snap, &seq) != 0) return;
        if (sess->has_snap && (int32_t)(seq - sess->last_snap_seq) <= 0) {
            return; /* Ignore out-of-order older snapshot */
        }
        sess->has_snap      = 1;
        sess->last_snap_seq = seq;
        sess->snapshots_rx++;

        if (sim == NULL) return;
        sim->mp_mode           = snap.mp_mode;
        sim->mp_team_scores[0] = snap.team_scores[0];
        sim->mp_team_scores[1] = snap.team_scores[1];
        sim->mp_match_over     = snap.match_over ? 1 : 0;

        for (i = 0u; i < OW_SIM_MAX_CTF_FLAGS; i++) {
            sim->ctf_flags[i] = snap.ctf_flags[i];
            if (sim->ctf_flags[i].team < 0 ||
                sim->ctf_flags[i].team >= (int32_t)OW_SIM_MAX_CTF_FLAGS) {
                sim->ctf_flags[i].team = (int32_t)i;
            }
        }

        /* Sync active projectiles from authoritative host snapshot */
        for (i = 0u; i < OW_SIM_MAX_PROJECTILES; i++) {
            if (i < (uint32_t)snap.proj_count && snap.projectiles[i].active) {
                const ow_msg_proj_snap *ps = &snap.projectiles[i];
                ow_sim_projectile *pr = &sim->projectiles[i];
                /* Until the next snapshot it coasts the way it went, and does
                 * no harm: only the host's shots do. */
                memset(pr, 0, sizeof *pr);
                pr->active            = 1;
                pr->weapon_id         = (int32_t)ps->weapon_id;
                pr->owner_unit        = -1;
                pr->owner_player_slot = (ps->owner_slot < OW_SIM_MAX_PLAYERS)
                                      ? (int32_t)ps->owner_slot : -1;
                pr->move.mover        = OW_PROJ_MOVER_LINEAR;
                pr->move.place        = (int32_t)i;
                pr->move.rests        = (ps->flags & 1u) ? 1 : 0;
                for (k = 0; k < 3; k++) {
                    pr->pos[k]      = ps->pos[k];
                    pr->prev_pos[k] = ps->pos[k];
                    pr->move.vel[k] = (float)ps->vel[k];
                }
                pr->ttl               = 30;
                pr->ttl_ms            = 500;
            } else {
                sim->projectiles[i].active = 0;
            }
        }
        ow_looks_sync(sim);

        /* Reconcile local player and set smooth interpolation targets for remote players */
        for (i = 0u; i < OW_SIM_MAX_PLAYERS; i++) {
            const ow_msg_player_snap *ps = &snap.players[i];
            ow_sim_remote_player *rp = &sim->players[i];
            if (!ps->active) {
                rp->active = 0;
                sess->interp[i].valid = 0;
                continue;
            }
            if (rp->active && !rp->alive && ps->alive && ps->hp > 0) {
                /* Never interpolate through a respawn. A predicted death
                 * can leave the local body down after HP recovers. */
                sess->interp[i].valid = 0;
                if ((int32_t)i == sim->local_player_slot) {
                    rp->combat.suit_class = (int32_t)ps->suit_class;
                    ow_combat_respawn_at(sim, (int)i, ps->pos);
                }
            }
            client_remote_death(sim, (int32_t)i, (int32_t)ps->hp);
            rp->active                     = 1;
            rp->alive                      = ps->alive ? 1 : 0;
            rp->combat.team                = (int32_t)ps->team;
            rp->combat.suit_class          = (int32_t)ps->suit_class;
            rp->vel[0]                     = (float)ps->vel[0];
            rp->vel[1]                     = (float)ps->vel[1];
            rp->vel[2]                     = (float)ps->vel[2];
            rp->hp                         = (int32_t)ps->hp;
            if (rp->max_hp < rp->hp) rp->max_hp = rp->hp;
            if (rp->max_hp <= 0) rp->max_hp = 50;
            rp->armor                      = (int32_t)ps->armor;
            if (rp->max_armor < rp->armor) rp->max_armor = rp->armor;
            if (rp->max_armor <= 0) rp->max_armor = 25;
            rp->jet_fuel                   = (int32_t)ps->jet_fuel;
            rp->jets_enabled               = (ps->suit_class == 0u) ? 0 : 1;
            rp->combat.active_weapon_slot  = (ps->active_weapon < OW_SIM_MAX_WEAPON_SLOTS)
                                           ? (int32_t)ps->active_weapon : 0;
            rp->grounded                   = (ps->state_bits & 1u) ? 1 : 0;
            rp->combat.glider_active       = (ps->state_bits & 2u) ? 1 : 0;
            rp->combat.score               = (int32_t)ps->score;
            rp->combat.kills               = (int32_t)ps->kills;
            rp->combat.deaths              = (int32_t)ps->deaths;
            if (rp->callsign[0] == '\0') {
                (void)snprintf(rp->callsign, sizeof(rp->callsign), "Pilot%u", (unsigned)i);
            }

            if ((int32_t)i == sim->local_player_slot) {
                /* Authoritative server reconciliation for local player */
                int32_t err = dist_3d_i32(sim->player.pos, ps->pos);
                if (err > 128 || sess->snapshots_rx <= 1u) {
                    rp->pos[0] = ps->pos[0];
                    rp->pos[1] = ps->pos[1];
                    rp->pos[2] = ps->pos[2];
                } else {
                    rp->pos[0] = (int32_t)((int64_t)sim->player.pos[0] +
                                           ((int64_t)ps->pos[0] - (int64_t)sim->player.pos[0]) / 2);
                    rp->pos[1] = (int32_t)((int64_t)sim->player.pos[1] +
                                           ((int64_t)ps->pos[1] - (int64_t)sim->player.pos[1]) / 2);
                    rp->pos[2] = (int32_t)((int64_t)sim->player.pos[2] +
                                           ((int64_t)ps->pos[2] - (int64_t)sim->player.pos[2]) / 2);
                }
                rp->yaw_deg   = sim->player.yaw_deg;
                rp->pitch_deg = sim->player.pitch_deg;
                ow_sim_sync_slot_to_local_player(sim);
            } else {
                ow_remote_interp *ip = &sess->interp[i];
                const unsigned motion = (unsigned)ps->state_bits >> 4;
                ow_body_state *body = &rp->combat.body;
                float target_yaw = (float)ps->yaw_cdeg * 0.01f;
                int32_t jump_d = dist_3d_i32(rp->pos, ps->pos);
                body->posture = (uint8_t)(motion == 15u ? 11u : motion ? motion - 1u : 0u);
                body->posture_rate = motion ? (body->posture == 6u || body->posture == 7u ? 11 : 8) : 0;
                body->jet_active = (uint8_t)(motion == 15u);
                if (!ip->valid || jump_d > 1024) {
                    rp->pos[0]     = ps->pos[0];
                    rp->pos[1]     = ps->pos[1];
                    rp->pos[2]     = ps->pos[2];
                    rp->yaw_deg    = target_yaw;
                    rp->pitch_deg  = (float)ps->pitch_cdeg * 0.01f;
                    ip->prev_pos[0] = (float)ps->pos[0];
                    ip->prev_pos[1] = (float)ps->pos[1];
                    ip->prev_pos[2] = (float)ps->pos[2];
                    ip->prev_yaw    = target_yaw;
                } else {
                    ip->prev_pos[0] = (float)rp->pos[0];
                    ip->prev_pos[1] = (float)rp->pos[1];
                    ip->prev_pos[2] = (float)rp->pos[2];
                    ip->prev_yaw    = rp->yaw_deg;
                }
                ip->target_pos[0] = (float)ps->pos[0];
                ip->target_pos[1] = (float)ps->pos[1];
                ip->target_pos[2] = (float)ps->pos[2];
                ip->target_yaw    = target_yaw;
                ip->elapsed_s     = 0.0f;
                ip->duration_s    = 0.05f;
                ip->valid         = 1;
                rp->pitch_deg     = (float)ps->pitch_cdeg * 0.01f;
            }
        }
        cache_players_from_sim(sess, sim);
        break;
    }

    case OW_MSG_DAMAGE_EVENT: {
        ow_msg_damage_event dev;
        if (ow_net_proto_unpack_damage(data, (size_t)len, &dev, NULL) != 0) return;
        if (sim != NULL) {
            if (dev.victim_slot >= 0 && dev.victim_slot < (int32_t)OW_SIM_MAX_PLAYERS) {
                const ow_sim_remote_player *victim = &sim->players[dev.victim_slot];
                ow_sound(sim, victim->combat.gender == 0 ? 0x31 : 0x30, OW_SOUND_NOBODY, OW_SOUND_AS_IT_IS, victim->pos);
            }
        }
        break;
    }

    case OW_MSG_KILL_EVENT: {
        ow_msg_kill_event kev;
        char msg[128];
        if (ow_net_proto_unpack_kill(data, (size_t)len, &kev, NULL) != 0) return;
        if (sim != NULL) {
            if (kev.killer_slot >= 0 && (uint32_t)kev.killer_slot < OW_SIM_MAX_PLAYERS) {
                sim->players[kev.killer_slot].combat.score = kev.killer_score;
                if (kev.killer_slot == sim->local_player_slot) {
                    ow_sim_sync_slot_to_local_player(sim);
                }
            }
            if (kev.victim_slot >= 0 && (uint32_t)kev.victim_slot < OW_SIM_MAX_PLAYERS) {
                client_remote_death(sim, kev.victim_slot, 0);
                sim->players[kev.victim_slot].alive         = 0;
                sim->players[kev.victim_slot].hp            = 0;
                sim->players[kev.victim_slot].combat.deaths = kev.victim_deaths;
                if (kev.victim_slot == sim->local_player_slot) {
                    ow_sim_sync_slot_to_local_player(sim);
                }
            }
            (void)snprintf(msg, sizeof(msg), "Slot %d eliminated slot %d",
                           (int)kev.killer_slot, (int)kev.victim_slot);
            ow_sim_push_text_message(sim, msg);
        }
        break;
    }

    case OW_MSG_FLAG_EVENT: {
        ow_msg_flag_event fev;
        const char *verbs[4] = { "took", "dropped", "captured", "returned" };
        char msg[128];
        if (ow_net_proto_unpack_flag(data, (size_t)len, &fev, NULL) != 0) return;
        if (sim != NULL && fev.flag_team >= 0 && (uint32_t)fev.flag_team < OW_SIM_MAX_CTF_FLAGS) {
            ow_flag_state *fl = &sim->ctf_flags[fev.flag_team];
            fl->active = 1;
            fl->team   = fev.flag_team;
            fl->pos[0] = fev.pos[0];
            fl->pos[1] = fev.pos[1];
            fl->pos[2] = fev.pos[2];
            if (fev.event_kind == 0) {
                fl->state        = OW_FLAG_CARRIED;
                fl->carrier_slot = fev.actor_slot;
            } else if (fev.event_kind == 1) {
                fl->state        = OW_FLAG_DROPPED;
                fl->carrier_slot = -1;
            } else {
                fl->state        = OW_FLAG_AT_BASE;
                fl->carrier_slot = -1;
            }
            if (fev.event_kind == 0) ow_sound(sim, 0x68, OW_SOUND_NOBODY, OW_SOUND_AS_IT_IS, fl->pos);
            (void)snprintf(msg, sizeof(msg), "Flag %d %s by slot %d",
                           (int)fev.flag_team, verbs[fev.event_kind & 3], (int)fev.actor_slot);
            ow_sim_push_text_message(sim, msg);
        }
        break;
    }

    case OW_MSG_SCORE_SYNC: {
        int32_t ts[2] = {0, 0};
        int16_t ps[OW_SIM_MAX_PLAYERS];
        int16_t pk[OW_SIM_MAX_PLAYERS];
        int16_t pd[OW_SIM_MAX_PLAYERS];
        uint32_t i;
        if (ow_net_proto_unpack_score_sync(data, (size_t)len, ts, ps, pk, pd, NULL) != 0) return;
        if (sim != NULL) {
            sim->mp_team_scores[0] = ts[0];
            sim->mp_team_scores[1] = ts[1];
            for (i = 0u; i < OW_SIM_MAX_PLAYERS; i++) {
                sim->players[i].combat.score  = (int32_t)ps[i];
                sim->players[i].combat.kills  = (int32_t)pk[i];
                sim->players[i].combat.deaths = (int32_t)pd[i];
            }
            ow_sim_sync_slot_to_local_player(sim);
        }
        break;
    }

    case OW_MSG_CHAT: {
        ow_msg_chat chat;
        if (ow_net_proto_unpack_chat(data, (size_t)len, &chat, NULL) != 0) return;
        if (sim != NULL && chat.sender_slot >= 0 &&
            (uint32_t)chat.sender_slot < OW_SIM_MAX_PLAYERS &&
            chat.sender[0] != '\0') {
            copy_str(sim->players[chat.sender_slot].callsign,
                     sizeof(sim->players[chat.sender_slot].callsign), chat.sender);
        }
        sess_record_chat(sess, sim, &chat);
        break;
    }

    case OW_MSG_MATCH_END: {
        int32_t ws = -1, wt = -1, ts[2] = {0, 0};
        if (ow_net_proto_unpack_match_end(data, (size_t)len, &ws, &wt, ts, NULL) != 0) return;
        if (sim != NULL) {
            sim->mp_match_over     = 1;
            sim->mp_winner_slot    = ws;
            sim->mp_team_scores[0] = ts[0];
            sim->mp_team_scores[1] = ts[1];
            (void)wt;
        }
        break;
    }

    default:
        break;
    }
}

/* ---------------------------------------------------------------------------
 * Public Lifecycle & Session API (src/standalone/ow_net_proto.h)
 * --------------------------------------------------------------------------- */

void ow_net_session_config_defaults(ow_net_session_config *cfg)
{
    if (cfg == NULL) return;
    memset(cfg, 0, sizeof(*cfg));
    cfg->backend     = "webrtc";
    cfg->room        = "drop-bay-alpha";
    cfg->callsign    = "Pilot";
    cfg->max_players = OW_NET_MAX_PEERS;
    cfg->seed        = 1u;
}

int ow_net_session_create(ow_net_session **out_sess)
{
    ow_net_session *s;
    if (out_sess == NULL) return OW_NET_ERR_INVALID;
    *out_sess = NULL;
    s = (ow_net_session *)calloc(1u, sizeof(ow_net_session));
    if (s == NULL) return OW_NET_ERR_NOMEM;
    s->role = OW_NET_ROLE_OFFLINE;
#if !defined(__EMSCRIPTEN__)
    ow_smtx_init(&s->relay_mtx);
    s->relay_mtx_init = 1;
#endif
    *out_sess = s;
    return OW_NET_OK;
}

void ow_net_session_destroy(ow_net_session *sess)
{
    if (sess == NULL) return;
    ow_net_session_disconnect(sess);
#if !defined(__EMSCRIPTEN__)
    if (sess->relay_mtx_init) {
        ow_smtx_destroy(&sess->relay_mtx);
        sess->relay_mtx_init = 0;
    }
#endif
    free(sess);
}

void ow_net_session_disconnect(ow_net_session *sess)
{
    if (sess == NULL) return;

#if !defined(__EMSCRIPTEN__)
    sess_stop_relay(sess);
    if (sess->lobby_registered && sess->lobby_url[0] != '\0' &&
        sess->lobby_game_id[0] != '\0' && sess->lobby_host_token[0] != '\0') {
        (void)ow_lobby_close_game(sess->lobby_url, sess->lobby_game_id, sess->lobby_host_token);
    }
#endif
    sess->lobby_registered    = 0;
    sess->lobby_game_id[0]    = '\0';
    sess->lobby_host_token[0] = '\0';
    sess->lobby_poll_url[0]   = '\0';
    sess->lobby_answer_url[0] = '\0';

    if (sess->transport != NULL) {
        ow_net_leave(sess->transport);
        ow_net_shutdown(sess->transport);
        ow_net_destroy(sess->transport);
        sess->transport = NULL;
    }

    sess->role          = OW_NET_ROLE_OFFLINE;
    sess->connected     = 0;
    sess->welcomed      = 0;
    sess->hello_sent    = 0;
    sess->local_slot    = 0;
    sess->local_peer_id = OW_NET_PEER_NONE;
    sess->has_snap      = 0;
    sess->snap_accum_ms = 0u;
    sess->input_accum_ms = 0u;
    sess->local_signal_port = 0u;
    sess->snapshots_tx   = 0u;
    sess->snapshots_rx   = 0u;
    sess->inputs_tx      = 0u;
    sess->inputs_rx      = 0u;
    sess->signal_url[0]  = '\0';
    sess->mission[0]     = '\0';
    sess->custom_mis_url[0] = '\0';
    sess->last_downloaded_mis[0] = '\0';
    sess->chat_hist_count  = 0u;
    sess->chat_total_count = 0u;
    sess->host_elapsed_ms  = 0u;
    memset(sess->slot_peer_ids, 0, sizeof(sess->slot_peer_ids));
    memset(sess->slot_has_input, 0, sizeof(sess->slot_has_input));
    memset(sess->slot_welcomed, 0, sizeof(sess->slot_welcomed));
    memset(sess->slot_spawned, 0, sizeof(sess->slot_spawned));
    memset(sess->slot_was_alive, 0, sizeof(sess->slot_was_alive));
    memset(sess->slot_has_pending_loadout, 0, sizeof(sess->slot_has_pending_loadout));
    memset(sess->slot_pending_loadout, 0, sizeof(sess->slot_pending_loadout));
    memset(sess->slot_has_hello_ts, 0, sizeof(sess->slot_has_hello_ts));
    memset(sess->slot_last_hello_ms, 0, sizeof(sess->slot_last_hello_ms));
    memset(sess->slot_has_loadout_ts, 0, sizeof(sess->slot_has_loadout_ts));
    memset(sess->slot_last_loadout_ms, 0, sizeof(sess->slot_last_loadout_ms));
    memset(sess->slot_chat_last_ms, 0, sizeof(sess->slot_chat_last_ms));
    memset(sess->slot_chat_tokens, 0, sizeof(sess->slot_chat_tokens));
    memset(sess->cached_players, 0, sizeof(sess->cached_players));
    memset(sess->cached_callsigns, 0, sizeof(sess->cached_callsigns));
    memset(sess->chat_hist, 0, sizeof(sess->chat_hist));
    memset(sess->interp, 0, sizeof(sess->interp));
}

int ow_net_session_host(ow_net_session *sess, ow_sim *sim,
                        const ow_net_session_config *cfg)
{
    ow_net_session_config local_cfg;
    ow_net_config ncfg;
    ow_net_session_desc desc;
    ow_net_session_desc actual;
    ow_net_transport *t;
    int rc;

    if (sess == NULL) return OW_NET_ERR_INVALID;
    ow_net_session_disconnect(sess);

    ow_net_session_config_defaults(&local_cfg);
    if (cfg != NULL) local_cfg = *cfg;

    copy_str(sess->backend, sizeof(sess->backend),
             local_cfg.backend ? local_cfg.backend : "webrtc");
    copy_str(sess->callsign, sizeof(sess->callsign),
             (local_cfg.callsign && local_cfg.callsign[0]) ? local_cfg.callsign : "Pilot");
    copy_str(sess->session_name, sizeof(sess->session_name),
             (local_cfg.session_name && local_cfg.session_name[0])
                 ? local_cfg.session_name : "OpenOutwars Match");
    copy_str(sess->mission, sizeof(sess->mission),
             (local_cfg.mission && local_cfg.mission[0])
                 ? local_cfg.mission
                 : ((sim != NULL && sim->mission_name[0]) ? sim->mission_name : "mikhal1m"));
    copy_str(sess->password, sizeof(sess->password), local_cfg.password);
    copy_str(sess->lobby_url, sizeof(sess->lobby_url), local_cfg.lobby_url);
    copy_str(sess->room, sizeof(sess->room),
             (local_cfg.room && local_cfg.room[0]) ? local_cfg.room : "drop-bay-alpha");
    copy_str(sess->custom_missions_dir, sizeof(sess->custom_missions_dir),
             local_cfg.custom_missions_dir);
    copy_str(sess->serve_missions_dir, sizeof(sess->serve_missions_dir),
             local_cfg.serve_missions_dir);
    sess->mp_mode     = local_cfg.mp_mode;
    sess->max_players = (local_cfg.max_players >= 2u && local_cfg.max_players <= OW_NET_MAX_PEERS)
                      ? local_cfg.max_players : OW_NET_MAX_PEERS;
    sess->seed        = local_cfg.seed ? local_cfg.seed : 1u;
    sess->chat_cb     = local_cfg.chat_cb;
    sess->chat_ctx    = local_cfg.chat_ctx;

    t = create_transport_by_name(sess->backend);
    if (t == NULL) return OW_NET_ERR_UNSUPPORTED;

    ow_net_config_defaults(&ncfg);
    ncfg.local_callsign      = sess->callsign;
    /* In Dropzone relay mode (lobby_url set, no direct signal_url), bind the
     * local signaling HTTP server strictly to 127.0.0.1 and disable LAN beacon. */
    if (sess->lobby_url[0] != '\0' &&
        (local_cfg.signal_url == NULL || local_cfg.signal_url[0] == '\0')) {
        ncfg.signal_url         = "relay";
        ncfg.disable_lan_beacon = 1;
    } else {
        ncfg.signal_url         = local_cfg.signal_url;
    }
    ncfg.custom_missions_dir = sess->custom_missions_dir[0] ? sess->custom_missions_dir : NULL;
    ncfg.serve_missions_dir  = sess->serve_missions_dir[0] ? sess->serve_missions_dir : NULL;
    ncfg.signal_port         = local_cfg.signal_port;
    ncfg.lan_port            = local_cfg.lan_port;
    ncfg.ephemeral_lan_port  = (local_cfg.lan_port == 0u) ? 1 : 0;
    ncfg.backend_ctx         = local_cfg.loopback_hub;

    rc = ow_net_init(t, &ncfg);
    if (rc != OW_NET_OK) {
        ow_net_destroy(t);
        return rc;
    }

    ow_net_session_desc_defaults(&desc);
    copy_str(desc.name, sizeof(desc.name), sess->session_name);
    copy_str(desc.mission, sizeof(desc.mission), sess->mission);
    copy_str(desc.password, sizeof(desc.password), sess->password);
    desc.max_players = sess->max_players;
    desc.signal_port = local_cfg.signal_port;
    desc.lan_port    = local_cfg.lan_port;

    rc = ow_net_host(t, &desc);
    if (rc != OW_NET_OK) {
        ow_net_shutdown(t);
        ow_net_destroy(t);
        return rc;
    }

    sess->transport     = t;
    sess->role          = OW_NET_ROLE_HOST;
    sess->connected     = 1;
    sess->welcomed      = 1;
    sess->local_slot    = 0;
    sess->local_peer_id = ow_net_local_peer_id(t);
    sess->slot_peer_ids[0] = OW_NET_PEER_HOST;
    sess->snapshots_tx  = 0u;
    sess->snapshots_rx  = 0u;
    sess->inputs_tx     = 0u;
    sess->inputs_rx     = 0u;

    memset(&actual, 0, sizeof(actual));
    if (ow_net_get_session_desc(t, &actual) == OW_NET_OK && actual.signal_port != 0u) {
        sess->local_signal_port = actual.signal_port;
        (void)snprintf(sess->signal_url, sizeof(sess->signal_url),
                       "http://127.0.0.1:%u", (unsigned)actual.signal_port);
    } else if (local_cfg.signal_url != NULL && local_cfg.signal_url[0] != '\0') {
        copy_str(sess->signal_url, sizeof(sess->signal_url), local_cfg.signal_url);
    } else {
        copy_str(sess->signal_url, sizeof(sess->signal_url), "loopback://host");
    }

    if (sim != NULL) {
        uint32_t i;
        sim->local_player_slot = 0;
        sim->mp_client         = 0u;
        sim->mp_mode           = sess->mp_mode;
        sim->mp_match_over     = 0;
        sim->mp_winner_slot    = -1;
        sim->mp_team_scores[0] = 0;
        sim->mp_team_scores[1] = 0;
        for (i = 1u; i < OW_SIM_MAX_PLAYERS; i++) {
            memset(&sim->players[i], 0, sizeof(sim->players[i]));
        }
        sim->players[0].active  = 1;
        sim->players[0].peer_id = OW_NET_PEER_HOST;
        copy_str(sim->players[0].callsign, sizeof(sim->players[0].callsign), sess->callsign);
        sim->player.combat.team = 0;
        sim->player.combat.carrying_flag_team = -1;
        ow_sim_sync_local_player_to_slot(sim);
        init_ctf_flags_if_needed(sim);
        sess->prev_hp[0]          = sim->players[0].hp;
        sess->prev_kills[0]       = sim->players[0].combat.kills;
        sess->prev_deaths[0]      = sim->players[0].combat.deaths;
        sess->prev_flag_state[0]  = sim->ctf_flags[0].state;
        sess->prev_flag_state[1]  = sim->ctf_flags[1].state;
        sess->prev_team_scores[0] = 0;
        sess->prev_team_scores[1] = 0;
        sess->prev_match_over     = 0;
        cache_players_from_sim(sess, sim);
    }

#if !defined(__EMSCRIPTEN__)
    if (sess->lobby_url[0] != '\0') {
        ow_lobby_create_req lreq;
        ow_lobby_created_game created;
        int use_direct = (local_cfg.signal_url != NULL && local_cfg.signal_url[0] != '\0');
        memset(&lreq, 0, sizeof(lreq));
        lreq.room              = sess->room;
        lreq.name              = sess->session_name;
        lreq.host_callsign     = sess->callsign;
        lreq.mission           = sess->mission;
        lreq.mode              = mp_mode_label(sess->mp_mode);
        lreq.password          = sess->password[0] ? sess->password : NULL;
        lreq.signaling_mode    = use_direct ? "direct" : "relay";
        lreq.direct_signal_url = use_direct ? local_cfg.signal_url : NULL;
        lreq.max_players       = sess->max_players;

        rc = ow_lobby_create_game(sess->lobby_url, &lreq, &created);
        if (rc != OW_NET_OK) {
            ow_net_session_disconnect(sess);
            return rc;
        }
        /* Defense-in-depth origin pinning: never send X-Host-Token to an off-origin URL. */
        if ((created.poll_offers_url[0] != '\0' &&
             !ow_net_http_same_origin(sess->lobby_url, created.poll_offers_url)) ||
            (created.answer_url[0] != '\0' &&
             !ow_net_http_same_origin(sess->lobby_url, created.answer_url))) {
            ow_net_session_disconnect(sess);
            return OW_NET_ERR_SECURITY;
        }
        sess->lobby_registered = 1;
        copy_str(sess->lobby_game_id, sizeof(sess->lobby_game_id), created.game_id);
        copy_str(sess->lobby_host_token, sizeof(sess->lobby_host_token), created.host_token);
        copy_str(sess->lobby_poll_url, sizeof(sess->lobby_poll_url), created.poll_offers_url);
        copy_str(sess->lobby_answer_url, sizeof(sess->lobby_answer_url), created.answer_url);
        if (created.signal_url[0] != '\0') {
            copy_str(sess->signal_url, sizeof(sess->signal_url), created.signal_url);
        }
        if (!use_direct) {
            sess_start_relay(sess);
        }
    }
#endif

    return OW_NET_OK;
}

int ow_net_session_join(ow_net_session *sess, ow_sim *sim,
                        const ow_net_session_config *cfg)
{
    ow_net_session_config local_cfg;
    ow_net_config ncfg;
    ow_net_session_desc desc;
    ow_net_transport *t;
    int rc;

    if (sess == NULL) return OW_NET_ERR_INVALID;
    ow_net_session_disconnect(sess);

    ow_net_session_config_defaults(&local_cfg);
    if (cfg != NULL) local_cfg = *cfg;

    copy_str(sess->backend, sizeof(sess->backend),
             local_cfg.backend ? local_cfg.backend : "webrtc");
    copy_str(sess->callsign, sizeof(sess->callsign),
             (local_cfg.callsign && local_cfg.callsign[0]) ? local_cfg.callsign : "Pilot");
    copy_str(sess->signal_url, sizeof(sess->signal_url), local_cfg.signal_url);
    copy_str(sess->lobby_url, sizeof(sess->lobby_url), local_cfg.lobby_url);
    copy_str(sess->password, sizeof(sess->password), local_cfg.password);
    copy_str(sess->custom_missions_dir, sizeof(sess->custom_missions_dir),
             local_cfg.custom_missions_dir);
    sess->chat_cb  = local_cfg.chat_cb;
    sess->chat_ctx = local_cfg.chat_ctx;

    t = create_transport_by_name(sess->backend);
    if (t == NULL) return OW_NET_ERR_UNSUPPORTED;

    ow_net_config_defaults(&ncfg);
    ncfg.local_callsign      = sess->callsign;
    ncfg.signal_url          = sess->signal_url[0] ? sess->signal_url : NULL;
    ncfg.custom_missions_dir = sess->custom_missions_dir[0] ? sess->custom_missions_dir : NULL;
    ncfg.backend_ctx         = local_cfg.loopback_hub;

    rc = ow_net_init(t, &ncfg);
    if (rc != OW_NET_OK) {
        ow_net_destroy(t);
        return rc;
    }

    ow_net_session_desc_defaults(&desc);
    copy_str(desc.password, sizeof(desc.password), sess->password);

    rc = ow_net_join(t, sess->signal_url[0] ? sess->signal_url : NULL, &desc);
    if (rc != OW_NET_OK) {
        ow_net_shutdown(t);
        ow_net_destroy(t);
        return rc;
    }

    sess->transport      = t;
    sess->role           = OW_NET_ROLE_CLIENT;
    sess->local_peer_id  = ow_net_local_peer_id(t);
    sess->connected      = (sess->local_peer_id != OW_NET_PEER_NONE) ? 1 : 0;
    sess->welcomed       = 0;
    sess->hello_sent     = 0;
    sess->hello_retry_ms = 0u;
    sess->has_snap       = 0;
    sess->snapshots_tx   = 0u;
    sess->snapshots_rx   = 0u;
    sess->inputs_tx      = 0u;
    sess->inputs_rx      = 0u;

    /* For synchronous transports (loopback / desktop webrtc), send HELLO immediately.
     * For async transports (browser WASM WebRTC), HELLO is sent when PEER_JOIN fires. */
    if (sess->connected) {
        client_send_hello(sess, sim);
    }
    return OW_NET_OK;
}

int ow_net_session_step(ow_net_session *sess, ow_sim *sim, uint32_t dt_ms)
{
    ow_net_event evs[32];
    uint32_t n, i;

    if (sess == NULL || sess->role == OW_NET_ROLE_OFFLINE || sess->transport == NULL) {
        if (sim != NULL) sim->mp_client = 0u;
        return 0;
    }
    if (dt_ms == 0u) dt_ms = OW_SESS_SNAP_PERIOD_MS;

    n = ow_net_poll(sess->transport, evs, 32u);

    if (sess->role == OW_NET_ROLE_HOST) {
        uint32_t guest_count = 0u;
        sess->host_elapsed_ms += (uint64_t)dt_ms;

        for (i = 0u; i < n; i++) {
            const ow_net_event *ev = &evs[i];
            if (ev->type == OW_NET_EVT_PEER_JOIN) {
                int slot = alloc_slot_for_peer(sess, sim, ev->peer_id);
                if (slot >= 1 && sim != NULL && !sim->players[slot].active) {
                    int32_t spos[3];
                    float syaw = 0.0f;
                    memset(&sim->players[slot], 0, sizeof(sim->players[slot]));
                    sim->players[slot].active  = 1;
                    sim->players[slot].alive   = 1;
                    sim->players[slot].peer_id = ev->peer_id;
                    sim->players[slot].hp      = 50;
                    sim->players[slot].max_hp  = 50;
                    sim->players[slot].armor   = 25;
                    sim->players[slot].max_armor = 25;
                    sim->players[slot].jet_fuel = 340;
                    sim->players[slot].grounded = 1;
                    sim->players[slot].jets_enabled = 1;
                    sim->players[slot].combat.team = slot & 1;
                    sim->players[slot].combat.suit_class = 1;
                    sim->players[slot].combat.carrying_flag_team = -1;
                    copy_str(sim->players[slot].callsign, sizeof(sim->players[slot].callsign),
                             ev->peer_name[0] ? ev->peer_name : "Guest");
                    compute_spawn_pos(sim, slot, spos, &syaw);
                    memcpy(sim->players[slot].pos, spos, sizeof(spos));
                    sim->players[slot].yaw_deg = syaw;
                    sess->slot_was_alive[slot] = 1u;
                }
            } else if (ev->type == OW_NET_EVT_PEER_LEAVE) {
                int slot = find_slot_by_peer(sess, ev->peer_id);
                if (slot >= 1) {
                    uint32_t fi;
                    sess->slot_peer_ids[slot]            = OW_NET_PEER_NONE;
                    sess->slot_has_input[slot]           = 0;
                    sess->slot_welcomed[slot]            = 0u;
                    sess->slot_spawned[slot]             = 0u;
                    sess->slot_was_alive[slot]           = 0u;
                    sess->slot_has_pending_loadout[slot] = 0u;
                    sess->slot_has_hello_ts[slot]        = 0u;
                    sess->slot_has_loadout_ts[slot]      = 0u;
                    sess->slot_chat_tokens[slot]         = 0u;
                    if (sim != NULL) {
                        for (fi = 0u; fi < OW_SIM_MAX_CTF_FLAGS; fi++) {
                            if (sim->ctf_flags[fi].active &&
                                sim->ctf_flags[fi].state == OW_FLAG_CARRIED &&
                                sim->ctf_flags[fi].carrier_slot == slot) {
                                sim->ctf_flags[fi].state         = OW_FLAG_DROPPED;
                                sim->ctf_flags[fi].carrier_slot  = -1;
                                sim->ctf_flags[fi].drop_timer_ms = 15000;
                                memcpy(sim->ctf_flags[fi].pos, sim->players[slot].pos,
                                       sizeof(sim->ctf_flags[fi].pos));
                                sim->players[slot].combat.carrying_flag_team = -1;
                                host_broadcast_flag_event(sess, (int32_t)fi, slot, 1,
                                                          sim->players[slot].pos);
                            }
                        }
                        sim->players[slot].active  = 0;
                        sim->players[slot].alive   = 0;
                        sim->players[slot].peer_id = OW_NET_PEER_NONE;
                    }
                }
            } else if (ev->type == OW_NET_EVT_DATA && ev->data != NULL && ev->data_len > 0u) {
                host_handle_packet(sess, sim, ev->peer_id, ev->data, ev->data_len);
            }
        }

        if (sim != NULL) {
            ow_sim_sync_local_player_to_slot(sim);
            if (ow_weapon_get(0) == NULL) {
                host_step_remote_players_fallback(sess, sim, dt_ms);
            } else {
                host_sync_combat_deltas(sess, sim);
            }
            /* Apply deferred pending_loadout ONLY upon authoritative respawn transition */
            for (i = 1u; i < OW_SIM_MAX_PLAYERS; i++) {
                if (!sim->players[i].active) {
                    sess->slot_was_alive[i] = 0u;
                    continue;
                }
                if (sess->slot_has_pending_loadout[i] &&
                    !sess->slot_was_alive[i] && sim->players[i].alive &&
                    !slot_is_carrying_objective(sim, (int)i)) {
                    ow_msg_loadout pend = sess->slot_pending_loadout[i];
                    sim->players[i].combat.team = pend.team & 1;
                    ow_combat_apply_suit_loadout(sim, (int)i, pend.suit_class,
                                                 pend.gender, pend.weapons);
                    sess->slot_has_pending_loadout[i] = 0u;
                    sess->prev_hp[i] = sim->players[i].hp;
                    host_send_spawn_and_loadout(sess, sim, OW_NET_PEER_BROADCAST, (int32_t)i);
                }
                sess->slot_was_alive[i] = sim->players[i].alive ? 1u : 0u;
            }
            cache_players_from_sim(sess, sim);
        }

        for (i = 1u; i < OW_SIM_MAX_PLAYERS; i++) {
            if (sess->slot_peer_ids[i] != OW_NET_PEER_NONE) guest_count++;
        }

        /* 30Hz authoritative WORLD_SNAPSHOT on "ow-unrel" */
        sess->snap_accum_ms += dt_ms;
        if (sess->snap_accum_ms >= OW_SESS_SNAP_PERIOD_MS) {
            sess->snap_accum_ms %= OW_SESS_SNAP_PERIOD_MS;
            if (sim != NULL && guest_count > 0u) {
                ow_msg_world_snapshot snap;
                uint8_t pkt[2048];
                size_t plen = 0u;
                build_snapshot_from_sim(sim, &snap);
                if (ow_net_proto_pack_snapshot(&snap, ++sess->snap_seq,
                                               pkt, sizeof(pkt), &plen) == 0) {
                    (void)ow_net_send(sess->transport, OW_NET_PEER_BROADCAST,
                                      pkt, (uint32_t)plen, 0);
                    sess->snapshots_tx++;
                }
            }
        }
        return 0;
    }

    /* Client role */
    for (i = 0u; i < n; i++) {
        const ow_net_event *ev = &evs[i];
        if (ev->type == OW_NET_EVT_PEER_JOIN) {
            sess->local_peer_id = ow_net_local_peer_id(sess->transport);
            if (sim != NULL && ev->peer_id == OW_NET_PEER_HOST && ev->peer_name[0] != '\0') {
                copy_str(sim->players[0].callsign, sizeof(sim->players[0].callsign), ev->peer_name);
            }
            if (sess->local_peer_id != OW_NET_PEER_NONE) {
                sess->connected = 1;
                if (!sess->hello_sent) {
                    client_send_hello(sess, sim);
                }
            }
        } else if (ev->type == OW_NET_EVT_DISCONNECTED) {
            if (ev->peer_id == OW_NET_PEER_HOST || ev->peer_id == OW_NET_PEER_NONE) {
                sess->connected     = 0;
                sess->welcomed      = 0;
                sess->local_peer_id = OW_NET_PEER_NONE;
                if (sim != NULL) {
                    ow_sim_push_text_message(sim, "Disconnected from host");
                }
            }
        } else if (ev->type == OW_NET_EVT_DATA && ev->data != NULL && ev->data_len > 0u) {
            /* CRITICAL: Only accept authoritative OWP2 packets originating from the host. */
            if (ev->peer_id == OW_NET_PEER_HOST) {
                client_handle_packet(sess, sim, ev->data, ev->data_len);
            }
        }
    }

    /* Check transport liveness for async WebRTC connections */
    {
        uint32_t pid = ow_net_local_peer_id(sess->transport);
        sess->local_peer_id = pid;
        if (pid != OW_NET_PEER_NONE) {
            sess->connected = 1;
            if (!sess->welcomed) {
                sess->hello_retry_ms += dt_ms;
                if (!sess->hello_sent || sess->hello_retry_ms >= OW_SESS_HELLO_RETRY_MS) {
                    client_send_hello(sess, sim);
                }
            }
        }
    }

    /* Smooth interpolation of remote players */
    if (sim != NULL) {
        float dt_s = (float)dt_ms * 0.001f;
        sim->mp_client = (uint8_t)(sess->welcomed != 0);
        for (i = 0u; i < OW_SIM_MAX_PLAYERS; i++) {
            ow_remote_interp *ip = &sess->interp[i];
            ow_sim_remote_player *rp = &sim->players[i];
            float alpha;
            if (!rp->active || (int32_t)i == sim->local_player_slot || !ip->valid) continue;
            ip->elapsed_s += dt_s;
            alpha = (ip->duration_s > 0.0001f) ? (ip->elapsed_s / ip->duration_s) : 1.0f;
            if (alpha > 1.0f) alpha = 1.0f;
            rp->pos[0]  = clamp_f64_to_i32((double)ip->prev_pos[0] +
                                           ((double)ip->target_pos[0] - (double)ip->prev_pos[0]) * (double)alpha);
            rp->pos[1]  = clamp_f64_to_i32((double)ip->prev_pos[1] +
                                           ((double)ip->target_pos[1] - (double)ip->prev_pos[1]) * (double)alpha);
            rp->pos[2]  = clamp_f64_to_i32((double)ip->prev_pos[2] +
                                           ((double)ip->target_pos[2] - (double)ip->prev_pos[2]) * (double)alpha);
            rp->yaw_deg = lerp_angle_deg(ip->prev_yaw, ip->target_yaw, alpha);
        }
        cache_players_from_sim(sess, sim);
    }

    /* 30Hz unreliable CLIENT_INPUT on "ow-unrel" */
    if (sess->connected && sess->welcomed && sim != NULL) {
        sess->input_accum_ms += dt_ms;
        if (sess->input_accum_ms >= OW_SESS_INPUT_PERIOD_MS) {
            ow_msg_client_input inp;
            uint8_t pkt[64];
            size_t plen = 0u;
            sess->input_accum_ms %= OW_SESS_INPUT_PERIOD_MS;
            memset(&inp, 0, sizeof(inp));
            inp.seq         = ++sess->input_seq;
            inp.actions     = ow_sim_resolve_actions(&sim->input); /* his keys too */
            inp.yaw_deg     = sim->player.yaw_deg;
            inp.pitch_deg   = sim->player.pitch_deg;
            inp.aim[0]      = (int16_t)sim->player.combat.body.aim_off[0];
            inp.aim[1]      = (int16_t)sim->player.combat.body.aim_off[2];
            inp.weapon_slot = (sim->player.combat.active_weapon_slot >= 0 &&
                               sim->player.combat.active_weapon_slot < (int32_t)OW_SIM_MAX_WEAPON_SLOTS)
                            ? sim->player.combat.active_weapon_slot : 0;
            inp.client_tick = (uint32_t)sim->tick;
            if (ow_net_proto_pack_input(&inp, pkt, sizeof(pkt), &plen) == 0) {
                (void)ow_net_send(sess->transport, OW_NET_PEER_HOST, pkt, (uint32_t)plen, 0);
                sess->inputs_tx++;
            }
        }
    }
    return 0;
}

int ow_net_session_send_chat(ow_net_session *sess, const char *text)
{
    ow_msg_chat chat;
    uint8_t pkt[512];
    size_t plen = 0u;
    uint32_t dst;
    int rc;

    if (sess == NULL || text == NULL || text[0] == '\0') return OW_NET_ERR_INVALID;
    if (sess->role == OW_NET_ROLE_OFFLINE || sess->transport == NULL || !sess->connected) {
        return OW_NET_ERR_STATE;
    }

    memset(&chat, 0, sizeof(chat));
    chat.sender_slot = sess->local_slot;
    copy_str(chat.sender, sizeof(chat.sender), sess->callsign[0] ? sess->callsign : "Pilot");
    copy_str(chat.text, sizeof(chat.text), text);

    if (ow_net_proto_pack_chat(&chat, ++sess->rel_seq, pkt, sizeof(pkt), &plen) != 0) {
        return OW_NET_ERR_INVALID;
    }

    dst = (sess->role == OW_NET_ROLE_HOST) ? OW_NET_PEER_BROADCAST : OW_NET_PEER_HOST;
    rc  = ow_net_send(sess->transport, dst, pkt, (uint32_t)plen, 1);
    if (rc == OW_NET_OK && sess->role == OW_NET_ROLE_HOST) {
        /* Host records its own outgoing chat immediately (client sees authoritative echo). */
        sess_record_chat(sess, NULL, &chat);
    }
    return rc;
}

ow_net_session_role ow_net_session_get_role(const ow_net_session *sess)
{
    return (sess != NULL) ? sess->role : OW_NET_ROLE_OFFLINE;
}

int ow_net_session_is_connected(const ow_net_session *sess)
{
    return (sess != NULL && sess->connected) ? 1 : 0;
}

int ow_net_session_local_slot(const ow_net_session *sess)
{
    return (sess != NULL) ? (int)sess->local_slot : 0;
}

int ow_net_session_get_signal_url(const ow_net_session *sess,
                                  char *out_buf, size_t out_cap)
{
    if (out_buf != NULL && out_cap > 0u) out_buf[0] = '\0';
    if (sess == NULL || out_buf == NULL || out_cap == 0u || sess->signal_url[0] == '\0') {
        return -1;
    }
    copy_str(out_buf, out_cap, sess->signal_url);
    return 0;
}

uint32_t ow_net_session_get_chat_count(const ow_net_session *sess)
{
    return (sess != NULL) ? sess->chat_total_count : 0u;
}

int ow_net_session_get_last_downloaded_mission(const ow_net_session *sess,
                                               char *out_buf, size_t out_cap)
{
    if (out_buf != NULL && out_cap > 0u) out_buf[0] = '\0';
    if (sess == NULL || out_buf == NULL || out_cap == 0u ||
        sess->last_downloaded_mis[0] == '\0') {
        return -1;
    }
    copy_str(out_buf, out_cap, sess->last_downloaded_mis);
    return 0;
}

int ow_net_session_serialize_chat_json(const ow_net_session *sess,
                                       char *out_buf, size_t out_cap)
{
    ow_jw w;
    uint32_t i;
    char tmp[64];

    if (out_buf == NULL || out_cap < 4u) return -1;
    w.buf = out_buf;
    w.cap = out_cap;
    w.pos = 0u;
    w.overflow = 0;
    out_buf[0] = '\0';

    jw_raw(&w, "[");
    if (sess != NULL) {
        for (i = 0u; i < sess->chat_hist_count; i++) {
            const ow_msg_chat *c = &sess->chat_hist[i];
            if (i > 0u) jw_raw(&w, ",");
            (void)snprintf(tmp, sizeof(tmp), "{\"slot\":%d,\"sender\":", (int)c->sender_slot);
            jw_raw(&w, tmp);
            jw_str(&w, c->sender);
            jw_raw(&w, ",\"text\":");
            jw_str(&w, c->text);
            jw_raw(&w, "}");
        }
    }
    jw_raw(&w, "]");
    return w.overflow ? -1 : (int)w.pos;
}

int ow_net_session_serialize_roster_json(const ow_net_session *sess, const ow_sim *sim,
                                         char *out_buf, size_t out_cap)
{
    ow_jw w;
    char tmp[256];
    uint32_t i;
    int first = 1;

    if (out_buf == NULL || out_cap < 32u) return -1;
    w.buf = out_buf;
    w.cap = out_cap;
    w.pos = 0u;
    w.overflow = 0;
    out_buf[0] = '\0';

    (void)snprintf(tmp, sizeof(tmp),
                   "{\"local_slot\":%d,\"mp_mode\":%u,\"team_scores\":[%d,%d],\"players\":[",
                   (sess != NULL) ? (int)sess->local_slot : (sim ? (int)sim->local_player_slot : 0),
                   (unsigned)(sim ? sim->mp_mode : (sess ? sess->mp_mode : 0u)),
                   (int)(sim ? sim->mp_team_scores[0] : 0),
                   (int)(sim ? sim->mp_team_scores[1] : 0));
    jw_raw(&w, tmp);

    for (i = 0u; i < OW_SIM_MAX_PLAYERS; i++) {
        if (sim != NULL) {
            const ow_sim_remote_player *rp = &sim->players[i];
            if (!rp->active) continue;
            if (!first) jw_raw(&w, ",");
            first = 0;
            (void)snprintf(tmp, sizeof(tmp), "{\"slot\":%u,\"callsign\":", (unsigned)i);
            jw_raw(&w, tmp);
            jw_str(&w, rp->callsign);
            (void)snprintf(tmp, sizeof(tmp),
                           ",\"team\":%d,\"suit\":%d,\"alive\":%s,\"hp\":%d,\"armor\":%d,"
                           "\"pos\":[%d,%d,%d],\"yaw\":%.2f,\"score\":%d,\"kills\":%d,\"deaths\":%d}",
                           (int)rp->combat.team, (int)rp->combat.suit_class,
                           rp->alive ? "true" : "false",
                           (int)rp->hp, (int)rp->armor,
                           (int)rp->pos[0], (int)rp->pos[1], (int)rp->pos[2],
                           (double)rp->yaw_deg,
                           (int)rp->combat.score, (int)rp->combat.kills, (int)rp->combat.deaths);
            jw_raw(&w, tmp);
        } else if (sess != NULL && sess->cached_players[i].active) {
            const ow_msg_player_snap *ps = &sess->cached_players[i];
            if (!first) jw_raw(&w, ",");
            first = 0;
            (void)snprintf(tmp, sizeof(tmp), "{\"slot\":%u,\"callsign\":", (unsigned)i);
            jw_raw(&w, tmp);
            jw_str(&w, sess->cached_callsigns[i]);
            (void)snprintf(tmp, sizeof(tmp),
                           ",\"team\":%u,\"suit\":%u,\"alive\":%s,\"hp\":%d,\"armor\":%d,"
                           "\"pos\":[%d,%d,%d],\"yaw\":%.2f,\"score\":%d,\"kills\":%d,\"deaths\":%d}",
                           (unsigned)ps->team, (unsigned)ps->suit_class,
                           ps->alive ? "true" : "false",
                           (int)ps->hp, (int)ps->armor,
                           (int)ps->pos[0], (int)ps->pos[1], (int)ps->pos[2],
                           (double)ps->yaw_cdeg * 0.01,
                           (int)ps->score, (int)ps->kills, (int)ps->deaths);
            jw_raw(&w, tmp);
        }
    }

    jw_raw(&w, "],\"ctf_flags\":[");
    if (sim != NULL) {
        for (i = 0u; i < OW_SIM_MAX_CTF_FLAGS; i++) {
            const ow_flag_state *fl = &sim->ctf_flags[i];
            if (i > 0u) jw_raw(&w, ",");
            (void)snprintf(tmp, sizeof(tmp),
                           "{\"active\":%s,\"team\":%d,\"state\":%d,\"carrier\":%d,\"pos\":[%d,%d,%d]}",
                           fl->active ? "true" : "false",
                           (int)fl->team, (int)fl->state, (int)fl->carrier_slot,
                           (int)fl->pos[0], (int)fl->pos[1], (int)fl->pos[2]);
            jw_raw(&w, tmp);
        }
    }
    jw_raw(&w, "]}");
    return w.overflow ? -1 : (int)w.pos;
}

int ow_net_session_serialize_status_json(const ow_net_session *sess,
                                         char *out_buf, size_t out_cap)
{
    ow_jw w;
    char tmp[384];
    const char *role_str = "offline";
    uint32_t i;
    int first = 1;

    if (out_buf == NULL || out_cap < 48u) return -1;
    w.buf = out_buf;
    w.cap = out_cap;
    w.pos = 0u;
    w.overflow = 0;
    out_buf[0] = '\0';

    if (sess == NULL) {
        jw_raw(&w, "{\"role\":\"offline\",\"connected\":false,\"welcomed\":false,\"slot\":0}");
        return w.overflow ? -1 : (int)w.pos;
    }

    if (sess->role == OW_NET_ROLE_HOST) role_str = "host";
    else if (sess->role == OW_NET_ROLE_CLIENT) role_str = "client";

    (void)snprintf(tmp, sizeof(tmp),
                   "{\"role\":\"%s\",\"connected\":%s,\"welcomed\":%s,"
                   "\"slot\":%d,\"peer_id\":%u,\"mp_mode\":%u,\"mission\":",
                   role_str,
                   sess->connected ? "true" : "false",
                   sess->welcomed ? "true" : "false",
                   (int)sess->local_slot,
                   (unsigned)sess->local_peer_id,
                   (unsigned)sess->mp_mode);
    jw_raw(&w, tmp);
    jw_str(&w, sess->mission);
    jw_raw(&w, ",\"signal_url\":");
    jw_str(&w, sess->signal_url);
    jw_raw(&w, ",\"lobby_game_id\":");
    jw_str(&w, sess->lobby_game_id);
    (void)snprintf(tmp, sizeof(tmp),
                   ",\"snapshots_tx\":%u,\"snapshots_rx\":%u,"
                   "\"inputs_tx\":%u,\"inputs_rx\":%u,\"chat_count\":%u,\"players\":[",
                   (unsigned)sess->snapshots_tx,
                   (unsigned)sess->snapshots_rx,
                   (unsigned)sess->inputs_tx,
                   (unsigned)sess->inputs_rx,
                   (unsigned)sess->chat_total_count);
    jw_raw(&w, tmp);

    for (i = 0u; i < OW_SIM_MAX_PLAYERS; i++) {
        const ow_msg_player_snap *ps = &sess->cached_players[i];
        if (!ps->active) continue;
        if (!first) jw_raw(&w, ",");
        first = 0;
        (void)snprintf(tmp, sizeof(tmp), "{\"slot\":%u,\"callsign\":", (unsigned)i);
        jw_raw(&w, tmp);
        jw_str(&w, sess->cached_callsigns[i]);
        (void)snprintf(tmp, sizeof(tmp),
                       ",\"alive\":%s,\"hp\":%d,\"armor\":%d,\"pos\":[%d,%d,%d],\"score\":%d}",
                       ps->alive ? "true" : "false",
                       (int)ps->hp, (int)ps->armor,
                       (int)ps->pos[0], (int)ps->pos[1], (int)ps->pos[2],
                       (int)ps->score);
        jw_raw(&w, tmp);
    }

    jw_raw(&w, "],\"recent_chat\":[");
    for (i = 0u; i < sess->chat_hist_count; i++) {
        const ow_msg_chat *c = &sess->chat_hist[i];
        if (i > 0u) jw_raw(&w, ",");
        (void)snprintf(tmp, sizeof(tmp), "{\"slot\":%d,\"sender\":", (int)c->sender_slot);
        jw_raw(&w, tmp);
        jw_str(&w, c->sender);
        jw_raw(&w, ",\"text\":");
        jw_str(&w, c->text);
        jw_raw(&w, "}");
    }
    jw_raw(&w, "]}");
    return w.overflow ? -1 : (int)w.pos;
}

#else /* OW_STANDALONE_HAVE_NET == 0: offline compile/link-safe stubs */

int ow_net_session_host_apply_damage(ow_net_session *sess, ow_sim *sim,
                                     int32_t attacker_slot, int32_t victim_slot,
                                     int32_t raw_dmg, int32_t min_dmg, int32_t weapon_id,
                                     const float dir[3]);
int ow_net_session_host_change_mission(ow_net_session *sess, ow_sim *sim,
                                       const char *mission, const char *custom_mis_url,
                                       uint8_t mp_mode, uint32_t seed);
int ow_net_session_serialize_chat_json(const ow_net_session *sess,
                                       char *out_buf, size_t out_cap);
int ow_net_session_serialize_roster_json(const ow_net_session *sess, const ow_sim *sim,
                                         char *out_buf, size_t out_cap);
uint32_t ow_net_session_get_chat_count(const ow_net_session *sess);
int ow_net_session_get_last_downloaded_mission(const ow_net_session *sess,
                                               char *out_buf, size_t out_cap);

struct ow_net_session {
    uint8_t offline_only;
};

void ow_net_session_config_defaults(ow_net_session_config *cfg)
{
    if (cfg == NULL) return;
    memset(cfg, 0, sizeof(*cfg));
    cfg->backend     = "none";
    cfg->room        = "drop-bay-alpha";
    cfg->callsign    = "Pilot";
    cfg->max_players = OW_NET_MAX_PEERS;
    cfg->seed        = 1u;
}

int ow_net_session_create(ow_net_session **out_sess)
{
    ow_net_session *s;
    if (out_sess == NULL) return OW_NET_ERR_INVALID;
    *out_sess = NULL;
    s = (ow_net_session *)calloc(1u, sizeof(ow_net_session));
    if (s == NULL) return OW_NET_ERR_NOMEM;
    s->offline_only = 1u;
    *out_sess = s;
    return OW_NET_OK;
}

void ow_net_session_destroy(ow_net_session *sess)
{
    free(sess);
}

void ow_net_session_disconnect(ow_net_session *sess)
{
    (void)sess;
}

int ow_net_session_host(ow_net_session *sess, ow_sim *sim,
                        const ow_net_session_config *cfg)
{
    (void)sim;
    (void)cfg;
    if (sess == NULL) return OW_NET_ERR_INVALID;
    return OW_NET_ERR_UNSUPPORTED;
}

int ow_net_session_join(ow_net_session *sess, ow_sim *sim,
                        const ow_net_session_config *cfg)
{
    (void)sim;
    (void)cfg;
    if (sess == NULL) return OW_NET_ERR_INVALID;
    return OW_NET_ERR_UNSUPPORTED;
}

int ow_net_session_step(ow_net_session *sess, ow_sim *sim, uint32_t dt_ms)
{
    (void)sess;
    (void)sim;
    (void)dt_ms;
    return 0;
}

int ow_net_session_send_chat(ow_net_session *sess, const char *text)
{
    (void)sess;
    (void)text;
    return OW_NET_ERR_UNSUPPORTED;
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

uint32_t ow_net_session_get_chat_count(const ow_net_session *sess)
{
    (void)sess;
    return 0u;
}

int ow_net_session_get_last_downloaded_mission(const ow_net_session *sess,
                                               char *out_buf, size_t out_cap)
{
    (void)sess;
    if (out_buf != NULL && out_cap > 0u) out_buf[0] = '\0';
    return -1;
}

int ow_net_session_host_apply_damage(ow_net_session *sess, ow_sim *sim,
                                     int32_t attacker_slot, int32_t victim_slot,
                                     int32_t raw_dmg, int32_t min_dmg, int32_t weapon_id,
                                     const float dir[3])
{
    (void)sess; (void)sim; (void)attacker_slot; (void)victim_slot;
    (void)raw_dmg; (void)min_dmg; (void)weapon_id; (void)dir;
    return OW_NET_ERR_UNSUPPORTED;
}

int ow_net_session_host_change_mission(ow_net_session *sess, ow_sim *sim,
                                       const char *mission, const char *custom_mis_url,
                                       uint8_t mp_mode, uint32_t seed)
{
    (void)sess; (void)sim; (void)mission; (void)custom_mis_url;
    (void)mp_mode; (void)seed;
    return OW_NET_ERR_UNSUPPORTED;
}

int ow_net_session_serialize_chat_json(const ow_net_session *sess,
                                       char *out_buf, size_t out_cap)
{
    int n;
    (void)sess;
    if (out_buf == NULL || out_cap < 4u) return -1;
    n = snprintf(out_buf, out_cap, "[]");
    return (n < 0 || (size_t)n >= out_cap) ? -1 : n;
}

int ow_net_session_serialize_roster_json(const ow_net_session *sess, const ow_sim *sim,
                                         char *out_buf, size_t out_cap)
{
    int n;
    (void)sess;
    if (out_buf == NULL || out_cap < 32u) return -1;
    n = snprintf(out_buf, out_cap,
                 "{\"local_slot\":%d,\"mp_mode\":%u,\"team_scores\":[%d,%d],"
                 "\"players\":[],\"ctf_flags\":[]}",
                 sim ? (int)sim->local_player_slot : 0,
                 (unsigned)(sim ? sim->mp_mode : 0u),
                 (int)(sim ? sim->mp_team_scores[0] : 0),
                 (int)(sim ? sim->mp_team_scores[1] : 0));
    return (n < 0 || (size_t)n >= out_cap) ? -1 : n;
}

int ow_net_session_serialize_status_json(const ow_net_session *sess,
                                         char *out_buf, size_t out_cap)
{
    int n;
    (void)sess;
    if (out_buf == NULL || out_cap < 48u) return -1;
    n = snprintf(out_buf, out_cap,
                 "{\"role\":\"offline\",\"connected\":false,\"welcomed\":false,\"slot\":0}");
    return (n < 0 || (size_t)n >= out_cap) ? -1 : n;
}

#endif /* OW_STANDALONE_HAVE_NET */
