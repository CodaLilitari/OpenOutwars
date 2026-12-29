#ifndef OW_NET_PROTO_H
#define OW_NET_PROTO_H

/* OpenOutwars: what the machines of a network game say to one another around it, and the lobby's client.
 *
 * The game itself is the original's: every machine plays, and they tell one another how their players
 * stand and what happens (ow_peers.h). Here is what the original has in its waiting room besides, and
 * what our transports need because everybody is connected to the host only: he passes on what one guest
 * has to tell the others.
 *
 * Everything goes over the reliable channel and arrives in the order in which it was sent. A message is
 * eight bytes, "OWP2", the version and its type, and then what it says, the low byte first. A text is its
 * length and its bytes. */

#include "net/ow_net_transport.h"
#include "standalone/ow_peers.h"
#include "standalone/ow_sim.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OW_NET_PROTO_MAGIC        0x4F575032u /* "OWP2" */
#define OW_NET_PROTO_VERSION      4u
#define OW_NET_PROTO_HEADER_BYTES 8u
#define OW_NET_PROTO_MAX_BYTES    1024u
#define OW_NET_MAX_LOBBY_GAMES    64u
#define OW_NET_MAX_LOBBY_MISSIONS 64u
#define OW_NET_CHAT_MAX_BYTES     192u /* with the zero at its end */
#define OW_NET_URL_CAP            256u

/* ---- the waiting room ------------------------------------------------------ */

typedef struct ow_room_seat {
    uint8_t  there; /* somebody sits here. He */
    uint8_t  ready; /* wants to begin, */
    uint8_t  lacks; /* has not got the mission, */
    uint8_t  plays; /* is in the game that is on */
    uint32_t looks; /* OW_PEER_LOOKS_*, with his team */
    char     name[OW_PEER_NAME_CAP];
} ow_room_seat;

/* What everybody can see of a room (the original's session and settings, 0x71EAFC and 0x71EAA8) */
typedef struct ow_room {
    uint8_t      own, host;       /* the seats of whoever sits at this machine, and at the host */
    uint8_t      on;              /* 1 a game begins, and they load it, 2 it is on */
    uint8_t      mode;            /* ow_mp_mode, */
    uint8_t      max_players;     /* 2 to 8, or 1: nobody else can come */
    uint32_t     rules;           /* and the other rules, OW_PEER_RULE_* */
    uint32_t     allowed;         /* which suits and weapons one can have, OW_ROOM_* */
    uint32_t     game;            /* counts them */
    char         name[OW_NET_NAME_CAP];
    char         mission[OW_NET_NAME_CAP];
    char         mission_url[OW_NET_URL_CAP]; /* where one can get it, if it is not the game's own */
    uint8_t      mission_hash[32];            /* SHA-256 of its file */
    ow_room_seat seat[OW_PEERS];
} ow_room;

static inline int ow_room_is_for_one(const ow_room *r) { return r->max_players == 1u; }

/* The bits of .allowed (0x71F24C) */
#define OW_ROOM_SUIT      0  /* four of them */
#define OW_ROOM_WINGS     4
#define OW_ROOM_TECH      5  /* which of the four levels has been chosen */
#define OW_ROOM_SHOULDERS 9  /* eight weapons for the shoulders, */
#define OW_ROOM_RIFLES    17 /* four for the rifle, */
#define OW_ROOM_MINES     21 /* and three mines */

/* What a level of technology, 1 to 4, brings with it (0x45B6D4 to 0x45BB90). The wings are on. */
uint32_t ow_room_of_tech(int32_t level);
/* Which one that is, or 0 */
int32_t  ow_room_tech(uint32_t allowed);
/* The same looks, but whatever is not allowed is replaced by the next thing that is (0x4601E0, 0x460540) */
uint32_t ow_room_fit(uint32_t looks, uint32_t allowed);
/* What somebody has on who has chosen nothing yet (0x4575FC). His team is still to come. */
#define OW_ROOM_LOOKS     0x02101821u

/* The name of a kind of game, for the lobby and for whoever reads our lists */
const char *ow_room_mode_name(int32_t mode);

/* ---- messages -------------------------------------------------------------- */

typedef enum ow_net_msg_type {
    OW_MSG_HELLO   = 1,  /* a guest knocks */
    OW_MSG_REFUSED = 2,  /* and cannot come in, or has to go */
    OW_MSG_ROOM    = 3,  /* everything about the room, for each guest with his own seat */
    OW_MSG_LOOKS   = 4,  /* what he wants to put on, */
    OW_MSG_READY   = 5,  /* whether he wants to begin */
    OW_MSG_CHAT    = 6,
    OW_MSG_START   = 7,  /* the host has launched it: whoever plays loads the mission now, */
    OW_MSG_LOADED  = 8,  /* says that he is through, */
    OW_MSG_GO      = 9,  /* and begins when he hears this */
    OW_MSG_PEER    = 10, /* a message of the game itself, ow_peer_message */
    OW_MSG_OUT     = 11, /* somebody is not in the game any more, and who decides things from now on */
    OW_MSG_BACK    = 12  /* a guest has gone back to the waiting room */
} ow_net_msg_type;

typedef enum ow_net_refusal {
    OW_REFUSED_NOT     = 0,
    OW_REFUSED_VERSION = 1, /* the two do not speak the same */
    OW_REFUSED_FULL    = 2,
    OW_REFUSED_REMOVED = 3, /* the host does not want him */
    OW_REFUSED_GONE    = 4  /* there is no host any more. Nobody sends this. */
} ow_net_refusal;

typedef struct ow_net_msg {
    ow_net_msg_type type;
    uint32_t        game;    /* START, LOADED, GO, BACK: which one */
    uint8_t         slot;    /* CHAT who says it, OUT who is gone, PEER whose it is */
    int8_t          to;      /* PEER: for whom, or -1 for all others */
    uint8_t         yes;     /* READY, LOADED; CHAT for his team only */
    uint8_t         lacks;   /* READY */
    uint8_t         host;    /* OUT: who decides */
    uint8_t         players; /* GO: a bit for each */
    uint8_t         why;     /* REFUSED, ow_net_refusal */
    uint32_t        looks;   /* HELLO, LOOKS */
    char            text[OW_NET_CHAT_MAX_BYTES]; /* CHAT, and in HELLO his name */
    uint32_t        size;    /* PEER */
    uint8_t         bytes[OW_PEER_MESSAGE_CAP];
    ow_room         room;    /* ROOM */
} ow_net_msg;

/* Returns how many bytes it has, or OW_NET_ERR_INVALID when it does not fit or cannot be sent. */
int ow_net_pack(const ow_net_msg *msg, uint8_t *out, size_t cap);
/* 0, OW_NET_ERR_UNSUPPORTED for another version, or OW_NET_ERR_INVALID for anything that is not a whole
 * message of ours with nothing after it. What it says can still be nonsense. Every text ends within its
 * room and has only what one can see in it. */
int ow_net_unpack(const uint8_t *bytes, size_t size, ow_net_msg *out);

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
    int      playing; /* and does not wait for players */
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

/* What has changed at a game. The lobby keeps it for another minute then. */
typedef struct ow_lobby_update {
    const char *mission, *mode;       /* or NULL, as it was */
    int         playing;              /* 1 it is on, 0 it waits for players, -1 as it was */
    uint32_t    players, max_players; /* 0 for the last one: as it was */
} ow_lobby_update;

int ow_lobby_update_game(const char *lobby_url, const char *game_id,
                         const char *host_token, const ow_lobby_update *what);

int ow_lobby_heartbeat_game(const char *lobby_url, const char *game_id,
                            const char *host_token, uint32_t cur_players);

int ow_lobby_close_game(const char *lobby_url, const char *game_id,
                        const char *host_token);

int ow_lobby_list_missions(const char *lobby_url,
                           ow_lobby_mission_info *out_missions, uint32_t max_missions,
                           uint32_t *out_count);

int ow_lobby_download_mission(const char *lobby_url, const char *mission_name,
                              const char *dest_dir, char *out_saved_path, size_t out_cap);

/* The folder for missions from others, with those that it is in, if it is not there yet */
int ow_lobby_make_dir(const char *dir);

/* Any request, for whoever knows more about the lobby than this file. The caller frees *out_body. */
int ow_lobby_http_request(const char *url, const char *method,
                          const char *extra_header_name, const char *extra_header_val,
                          const uint8_t *req_body, size_t req_len,
                          uint32_t timeout_ms, size_t max_resp_bytes,
                          uint32_t *out_status, uint8_t **out_body, size_t *out_len);

int ow_lobby_download_mission_verified(const char *lobby_url, const char *mission_name,
                                       const char *expected_sha256_opt,
                                       const char *dest_dir,
                                       char *out_saved_path, size_t out_cap);

#ifdef __cplusplus
}
#endif

#endif /* OW_NET_PROTO_H */
