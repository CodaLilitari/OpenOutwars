#ifndef OW_NET_SESSION_H
#define OW_NET_SESSION_H

/* OpenOutwars: a network game from the waiting room to the points, over any of the transports.
 *
 * Whoever hosts has the room. His guests are connected to him only, so he passes on what they have to tell
 * one another, and when he goes the room is closed (in the original another machine takes over). In the
 * room everybody chooses his armour, weapons and team and says when he is ready, and the host the mission
 * and the rules. When all are ready he can launch: everybody loads the mission by himself, says so, and when
 * all are through it begins. From then on it is the original's game (ow_peers.h), and the session only carries
 * its messages. Whoever comes to the room meanwhile waits there for the next one.
 *
 * A frame of the program is: ow_net_session_step, an update of the game, ow_net_session_sends. */

#include "standalone/ow_net_proto.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ow_net_session ow_net_session;

typedef enum ow_net_session_role {
    OW_NET_ROLE_OFFLINE = 0,
    OW_NET_ROLE_HOST    = 1,
    OW_NET_ROLE_CLIENT  = 2
} ow_net_session_role;

/* Where whoever sits here is */
typedef enum ow_room_state {
    OW_ROOM_NONE     = 0,
    OW_ROOM_ENTERING = 1, /* he has knocked, */
    OW_ROOM_WAITING  = 2, /* is in the waiting room, also while others play, */
    OW_ROOM_LOADING  = 3, /* loads the mission or waits until the others have, */
    OW_ROOM_PLAYING  = 4
} ow_room_state;

typedef struct ow_net_session_config {
    const char *backend;             /* "webrtc", "loopback" or "none" */
    const char *signal_url;          /* a guest: where the host is. The host: his address, if everybody can reach it */
    const char *lobby_url;           /* the lobby that shows the game and through which they meet */
    const char *room;                /* the lobby's room for it, like "drop-bay-alpha" */
    const char *callsign;
    const char *password;
    const char *custom_missions_dir; /* where a mission goes that has to be fetched */
    const char *serve_missions_dir;  /* and from where a host gives them away himself */
    uint32_t    looks;               /* what he has on when he comes in, or 0 */
    uint32_t    seed;                /* something else every time */
    uint16_t    signal_port, lan_port;
    void       *loopback_hub;        /* ow_net_loopback_hub, for tests */
    /* the host's: name, mission, mission_url, mission_hash, mode, rules, allowed, max_players */
    ow_room     game;
} ow_net_session_config;

void ow_net_session_config_defaults(ow_net_session_config *cfg);
int  ow_net_session_create(ow_net_session **out);
void ow_net_session_destroy(ow_net_session *sess);

int  ow_net_session_host(ow_net_session *sess, const ow_net_session_config *cfg);
int  ow_net_session_join(ow_net_session *sess, const ow_net_session_config *cfg);
void ow_net_session_disconnect(ow_net_session *sess);

/* Reads what has come. The game's part of it goes to sim, which the next update reads. dt_ms is the time since
 * the last call. Returns 0. */
int  ow_net_session_step(ow_net_session *sess, ow_sim *sim, uint32_t dt_ms);
/* Sends what the last update of the game has to say to the others. */
void ow_net_session_sends(ow_net_session *sess, ow_sim *sim);

ow_net_session_role ow_net_session_get_role(const ow_net_session *sess);
ow_room_state       ow_net_session_state(const ow_net_session *sess);
/* The room, or NULL as long as he is not in one */
const ow_room      *ow_net_session_room(const ow_net_session *sess);
/* Why he is not in one any more, ow_net_refusal */
ow_net_refusal      ow_net_session_why(const ow_net_session *sess);
/* Where others can come in, a host's */
const char         *ow_net_session_signal_url(const ow_net_session *sess);

/* ---- in the waiting room. All of them return 0, or OW_NET_ERR_STATE when it is not the time for it. */

int  ow_net_session_set_looks(ow_net_session *sess, uint32_t looks);
int  ow_net_session_set_ready(ow_net_session *sess, int ready);
/* Whether he has not got the mission. Then he cannot be ready. */
int  ow_net_session_set_lacks(ow_net_session *sess, int lacks);
int  ow_net_session_say(ow_net_session *sess, const char *text, int to_team); /* also in the game */
/* The host only: the mission with its hash and where to get it, the rules, what one can have, for how many.
 * Another mission or other rules, and everybody has to say again that he is ready. */
int  ow_net_session_set_game(ow_net_session *sess, const ow_room *game);
int  ow_net_session_remove(ow_net_session *sess, int seat);
int  ow_net_session_launch(ow_net_session *sess); /* when all are ready */
int  ow_net_session_can_launch(const ow_net_session *sess);

/* ---- the game */

/* The room's mission has to be loaded now, */
int  ow_net_session_wants(const ow_net_session *sess);
/* and has been, into the sim of the next step, or could not be. */
void ow_net_session_loaded(ow_net_session *sess, int ok);
/* He leaves the game and is in the waiting room again. The next step does so by itself when his mission is over. */
void ow_net_session_back(ow_net_session *sess);

/* What has been said, the newest last. n counts them from 1, and 64 are kept. */
typedef struct ow_net_chat_line {
    uint32_t n;
    int8_t   slot; /* whose it is, or -1 for what happens in the room */
    uint8_t  team; /* only his team can read it */
    char     name[OW_PEER_NAME_CAP];
    char     text[OW_NET_CHAT_MAX_BYTES];
} ow_net_chat_line;
uint32_t ow_net_session_chat_count(const ow_net_session *sess);
/* The line with that number, or NULL when it is not there any more or not yet */
const ow_net_chat_line *ow_net_session_chat(const ow_net_session *sess, uint32_t n);

/* All of this for a page or a test. Returns its length, or a negative number when there is no room for it. */
int  ow_net_session_json(const ow_net_session *sess, char *out, size_t cap);

/* Fetches the room's mission from the lobby or the host, if it is not one of the game's own and there is a
 * place for it. Returns the file, or NULL. It can take a while. */
const char *ow_net_session_fetch_mission(ow_net_session *sess);

#ifdef __cplusplus
}
#endif

#endif /* OW_NET_SESSION_H */
