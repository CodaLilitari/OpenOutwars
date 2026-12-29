#ifndef OW_NET_PROTO_H
#define OW_NET_PROTO_H

/* OpenOutwars Stage 2 Frozen Contract: OWP2 Wire Protocol, MP Session & Dropzone Client.
 *
 * Owner of implementation: `parity-mp-dogfood` worker
 *   - src/standalone/ow_net_proto.c
 *   - src/standalone/ow_net_session.c
 *   - src/standalone/ow_lobby_client.c
 *   - src/wasm/ow_wasm_mp.c
 *   - web/mp_client.js
 *   - cmake/Stage2_MpDogfood.cmake (defines OW_STAGE2_HAVE_MP_PROTO=1)
 *
 * Wire protocol over ow_net_transport ("ow-rel" reliable + "ow-unrel" 30Hz unreliable):
 *   - Magic: 0x4F575032 ("OWP2"), version 3, 12-byte little-endian header
 *   - Reliable:   HELLO, WELCOME, MISSION_CHANGE, LOADOUT, SPAWN, DAMAGE_EVENT,
 *                 KILL_EVENT, FLAG_EVENT, SCORE_SYNC, CHAT, MATCH_END
 *   - Unreliable: CLIENT_INPUT (seq, actions, yaw, pitch, weapon_slot),
 *                 WORLD_SNAPSHOT (tick, players[8], projectiles, ctf_flags, scores)
 *   - Dropzone Lobby HTTP client targeting /api/v1/ endpoints and /mission/{name}
 */

#include "net/ow_net_transport.h"
#include "standalone/ow_sim.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OW_NET_PROTO_MAGIC        0x4F575032u /* "OWP2" */
#define OW_NET_PROTO_VERSION      3u
#define OW_NET_PROTO_HEADER_BYTES 12u
#define OW_NET_SNAP_HZ            30u
#define OW_NET_MAX_SNAP_PROJS     32u
#define OW_NET_MAX_LOBBY_GAMES    64u
#define OW_NET_MAX_LOBBY_MISSIONS 64u
#define OW_NET_CHAT_MAX_BYTES     192u

typedef enum ow_net_msg_type {
    /* Reliable ("ow-rel") */
    OW_MSG_HELLO          = 0x01u,
    OW_MSG_WELCOME        = 0x02u,
    OW_MSG_MISSION_CHANGE = 0x03u,
    OW_MSG_LOADOUT        = 0x04u,
    OW_MSG_SPAWN          = 0x05u,
    OW_MSG_DAMAGE_EVENT   = 0x06u,
    OW_MSG_KILL_EVENT     = 0x07u,
    OW_MSG_FLAG_EVENT     = 0x08u,
    OW_MSG_SCORE_SYNC     = 0x09u,
    OW_MSG_CHAT           = 0x0Au,
    OW_MSG_MATCH_END      = 0x0Bu,

    /* Unreliable ("ow-unrel", 30 Hz) */
    OW_MSG_CLIENT_INPUT   = 0x81u,
    OW_MSG_WORLD_SNAPSHOT = 0x82u
} ow_net_msg_type;

/* ---------------------------------------------------------------------------
 * Wire Packet Structs (packed explicitly in little-endian by ow_net_proto.c)
 * --------------------------------------------------------------------------- */

typedef struct ow_net_hdr {
    uint32_t magic;    /* OW_NET_PROTO_MAGIC */
    uint16_t version;  /* OW_NET_PROTO_VERSION */
    uint16_t msg_type; /* ow_net_msg_type */
    uint32_t seq;
} ow_net_hdr;

typedef struct ow_msg_hello {
    char     callsign[OW_NET_NAME_CAP];
    int32_t  suit_class;
    int32_t  gender;
    int32_t  weapons[5];
    uint32_t proto_ver;
} ow_msg_hello;

typedef struct ow_msg_welcome {
    int32_t  assigned_slot; /* 0..7 */
    uint32_t seed;
    uint8_t  mp_mode;
    char     mission[OW_NET_NAME_CAP];
    char     custom_mis_url[256];
} ow_msg_welcome;

typedef struct ow_msg_loadout {
    int32_t player_slot;
    int32_t suit_class;
    int32_t gender;
    int32_t team;
    int32_t weapons[5];
} ow_msg_loadout;

typedef struct ow_msg_client_input {
    uint32_t seq;
    uint64_t actions;
    float    yaw_deg;
    float    pitch_deg;
    int16_t  aim[2];       /* how far he aims away from that, down and to the right, in 4096ths */
    int32_t  weapon_slot;
    uint32_t client_tick;
} ow_msg_client_input;

typedef struct ow_msg_player_snap {
    uint8_t active;
    uint8_t alive;
    uint8_t team;
    uint8_t suit_class;
    int32_t pos[3];
    int16_t vel[3];
    int16_t yaw_cdeg;      /* yaw * 100 */
    int16_t pitch_cdeg;    /* pitch * 100 */
    int16_t hp;
    int16_t armor;
    int16_t jet_fuel;
    uint8_t active_weapon;
    uint8_t state_bits;    /* bits 0..3 grounded, glider, cloak, shield. High nibble:
                            * 0 unknown, 1..14 motion 0..13, 15 motion 11 with jets. */
    int16_t score;
    int16_t kills;
    int16_t deaths;
} ow_msg_player_snap;

typedef struct ow_msg_proj_snap {
    uint8_t active;
    uint8_t weapon_id;
    uint8_t owner_slot;
    uint8_t flags;
    int32_t pos[3];
    int16_t vel[3];
} ow_msg_proj_snap;

typedef struct ow_msg_world_snapshot {
    uint64_t           tick;
    uint8_t            mp_mode;
    uint8_t            player_count;
    uint8_t            proj_count;
    uint8_t            match_over;
    int32_t            team_scores[2];
    ow_msg_player_snap players[OW_SIM_MAX_PLAYERS];
    ow_msg_proj_snap   projectiles[OW_NET_MAX_SNAP_PROJS];
    ow_flag_state      ctf_flags[OW_SIM_MAX_CTF_FLAGS];
} ow_msg_world_snapshot;

typedef struct ow_msg_damage_event {
    int32_t attacker_slot;
    int32_t victim_slot;
    int32_t raw_dmg;
    int32_t min_dmg;
    int32_t weapon_id;
    float   dir[3];
} ow_msg_damage_event;

typedef struct ow_msg_kill_event {
    int32_t killer_slot;
    int32_t victim_slot;
    int32_t weapon_id;
    int32_t killer_score;
    int32_t victim_deaths;
} ow_msg_kill_event;

typedef struct ow_msg_flag_event {
    int32_t flag_team;
    int32_t actor_slot;
    int32_t event_kind; /* 0=take, 1=drop, 2=capture, 3=return */
    int32_t pos[3];
} ow_msg_flag_event;

typedef struct ow_msg_chat {
    int32_t sender_slot;
    char    sender[OW_NET_NAME_CAP];
    char    text[OW_NET_CHAT_MAX_BYTES];
} ow_msg_chat;

/* ---------------------------------------------------------------------------
 * Wire Codec Functions (src/standalone/ow_net_proto.c)
 * All return 0 on success, negative on error/truncation.
 * --------------------------------------------------------------------------- */

int ow_net_proto_peek_header(const uint8_t *buf, size_t len, ow_net_hdr *out_hdr);

int ow_net_proto_pack_hello(const ow_msg_hello *msg, uint32_t seq,
                            uint8_t *out, size_t cap, size_t *out_len);
int ow_net_proto_unpack_hello(const uint8_t *buf, size_t len,
                              ow_msg_hello *out, uint32_t *out_seq);

int ow_net_proto_pack_welcome(const ow_msg_welcome *msg, uint32_t seq,
                              uint8_t *out, size_t cap, size_t *out_len);
int ow_net_proto_unpack_welcome(const uint8_t *buf, size_t len,
                                ow_msg_welcome *out, uint32_t *out_seq);

int ow_net_proto_pack_loadout(const ow_msg_loadout *msg, uint32_t seq,
                              uint8_t *out, size_t cap, size_t *out_len);
int ow_net_proto_unpack_loadout(const uint8_t *buf, size_t len,
                                ow_msg_loadout *out, uint32_t *out_seq);

int ow_net_proto_pack_input(const ow_msg_client_input *msg,
                            uint8_t *out, size_t cap, size_t *out_len);
int ow_net_proto_unpack_input(const uint8_t *buf, size_t len,
                              ow_msg_client_input *out);

int ow_net_proto_pack_snapshot(const ow_msg_world_snapshot *msg, uint32_t seq,
                               uint8_t *out, size_t cap, size_t *out_len);
int ow_net_proto_unpack_snapshot(const uint8_t *buf, size_t len,
                                 ow_msg_world_snapshot *out, uint32_t *out_seq);

int ow_net_proto_pack_damage(const ow_msg_damage_event *msg, uint32_t seq,
                             uint8_t *out, size_t cap, size_t *out_len);
int ow_net_proto_unpack_damage(const uint8_t *buf, size_t len,
                               ow_msg_damage_event *out, uint32_t *out_seq);

int ow_net_proto_pack_kill(const ow_msg_kill_event *msg, uint32_t seq,
                           uint8_t *out, size_t cap, size_t *out_len);
int ow_net_proto_unpack_kill(const uint8_t *buf, size_t len,
                             ow_msg_kill_event *out, uint32_t *out_seq);

int ow_net_proto_pack_flag(const ow_msg_flag_event *msg, uint32_t seq,
                           uint8_t *out, size_t cap, size_t *out_len);
int ow_net_proto_unpack_flag(const uint8_t *buf, size_t len,
                             ow_msg_flag_event *out, uint32_t *out_seq);

int ow_net_proto_pack_chat(const ow_msg_chat *msg, uint32_t seq,
                           uint8_t *out, size_t cap, size_t *out_len);
int ow_net_proto_unpack_chat(const uint8_t *buf, size_t len,
                             ow_msg_chat *out, uint32_t *out_seq);

/* ---------------------------------------------------------------------------
 * Authoritative Host / Client MP Session Runtime (src/standalone/ow_net_session.c)
 * --------------------------------------------------------------------------- */

typedef struct ow_net_session ow_net_session;

typedef enum ow_net_session_role {
    OW_NET_ROLE_OFFLINE = 0,
    OW_NET_ROLE_HOST    = 1,
    OW_NET_ROLE_CLIENT  = 2
} ow_net_session_role;

typedef void (*ow_net_chat_cb)(const ow_msg_chat *chat, void *user_ctx);

typedef struct ow_net_session_config {
    const char    *backend;             /* "webrtc" | "loopback" | "none" */
    const char    *signal_url;          /* direct signal URL or lobby game URL */
    const char    *lobby_url;           /* optional Dropzone base URL for hosting/relay */
    const char    *room;                /* Dropzone room slug (e.g. "free-for-all") */
    const char    *callsign;
    const char    *session_name;
    const char    *mission;
    const char    *password;
    const char    *custom_missions_dir;
    const char    *serve_missions_dir;
    uint8_t        mp_mode;
    uint32_t       max_players;
    uint32_t       seed;
    uint16_t       signal_port;
    uint16_t       lan_port;
    void          *loopback_hub;        /* optional ow_net_loopback_hub* for tests */
    ow_net_chat_cb chat_cb;
    void          *chat_ctx;
} ow_net_session_config;

void                ow_net_session_config_defaults(ow_net_session_config *cfg);
int                 ow_net_session_create(ow_net_session **out_sess);
void                ow_net_session_destroy(ow_net_session *sess);

int                 ow_net_session_host(ow_net_session *sess, ow_sim *sim,
                                        const ow_net_session_config *cfg);
int                 ow_net_session_join(ow_net_session *sess, ow_sim *sim,
                                        const ow_net_session_config *cfg);
int                 ow_net_session_step(ow_net_session *sess, ow_sim *sim,
                                        uint32_t dt_ms);
int                 ow_net_session_send_chat(ow_net_session *sess, const char *text);
void                ow_net_session_disconnect(ow_net_session *sess);

ow_net_session_role ow_net_session_get_role(const ow_net_session *sess);
int                 ow_net_session_is_connected(const ow_net_session *sess);
int                 ow_net_session_local_slot(const ow_net_session *sess);
int                 ow_net_session_get_signal_url(const ow_net_session *sess,
                                                  char *out_buf, size_t out_cap);
int                 ow_net_session_serialize_status_json(const ow_net_session *sess,
                                                         char *out_buf, size_t out_cap);

/* ---------------------------------------------------------------------------
 * Dropzone Lobby HTTP Client (src/standalone/ow_lobby_client.c)
 * Targets Outwars Dropzone /api/v1/ endpoints and /mission/{name}.
 * --------------------------------------------------------------------------- */

typedef struct ow_lobby_game_info {
    char     id[64];
    char     room[64];
    char     name[OW_NET_NAME_CAP];
    char     host_callsign[OW_NET_NAME_CAP];
    char     mission[OW_NET_NAME_CAP];
    char     mode[32];
    char     signaling_mode[16]; /* "relay" or "direct" */
    char     signal_url[256];
    char     custom_mission_url[256];
    uint32_t cur_players;
    uint32_t max_players;
    int      has_password;
} ow_lobby_game_info;

typedef struct ow_lobby_mission_info {
    char     name[128];
    char     version[16];
    char     sha256[65];
    uint64_t size_bytes;
    char     download_url[256];
} ow_lobby_mission_info;

typedef struct ow_lobby_create_req {
    const char *room;
    const char *name;
    const char *host_callsign;
    const char *mission;
    const char *mode;
    const char *password;
    const char *signaling_mode;    /* "relay" or "direct" */
    const char *direct_signal_url; /* required when signaling_mode == "direct" */
    uint32_t    max_players;
} ow_lobby_create_req;

typedef struct ow_lobby_created_game {
    char game_id[64];
    char host_token[128];
    char signal_url[256];
    char poll_offers_url[256];
    char answer_url[256];
} ow_lobby_created_game;

int ow_lobby_list_games(const char *lobby_url, const char *room_opt,
                        ow_lobby_game_info *out_games, uint32_t max_games,
                        uint32_t *out_count);

int ow_lobby_create_game(const char *lobby_url, const ow_lobby_create_req *req,
                         ow_lobby_created_game *out_created);

int ow_lobby_heartbeat_game(const char *lobby_url, const char *game_id,
                            const char *host_token, uint32_t cur_players);

int ow_lobby_close_game(const char *lobby_url, const char *game_id,
                        const char *host_token);

int ow_lobby_list_missions(const char *lobby_url,
                           ow_lobby_mission_info *out_missions, uint32_t max_missions,
                           uint32_t *out_count);

int ow_lobby_download_mission(const char *lobby_url, const char *mission_name,
                              const char *dest_dir, char *out_saved_path, size_t out_cap);

int ow_lobby_download_mission_verified(const char *lobby_url, const char *mission_name,
                                       const char *expected_sha256_opt,
                                       const char *dest_dir,
                                       char *out_saved_path, size_t out_cap);

#ifdef __cplusplus
}
#endif

#endif /* OW_NET_PROTO_H */
