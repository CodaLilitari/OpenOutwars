#ifndef OW_GAME_NET_H
#define OW_GAME_NET_H

/* OpenOutwars: a network game in the engine. The session (ow_net_session.h) knows the room and carries what
 * the machines tell one another, and here is what it needs from the game's files: whether this machine has got
 * the room's mission, and loading it when the host launches. The menus only look at the session. */

#include "standalone/ow_net_session.h"

#ifdef __cplusplus
extern "C" {
#endif

struct ow_game;
struct ow_game_config;

typedef struct ow_game_net {
    ow_net_session *session;
    char     backend[16];
    char     lobby_url[OW_NET_URL_CAP];
    char     callsign[OW_NET_NAME_CAP];
    char     missions_dir[OW_NET_URL_CAP]; /* missions from others go there */
    uint32_t looks;             /* what he has put on last, or 0 */
    int32_t  launch;            /* ready at once, and as a host launch with so many players. 0 for whoever has menus */
    uint32_t seed;

    char     mission[OW_NET_NAME_CAP]; /* the one that has been looked for, */
    uint8_t  hash[32];
    int      has;               /* it is there, */
    char     file[OW_NET_URL_CAP + OW_NET_NAME_CAP + 8]; /* not among the game's own but here, */
    uint32_t again_ms;          /* and otherwise it is looked for again after a while */
    int      fetched;           /* 1 everybody has heard that it is not, 2 and the lobby and the host have been asked */
} ow_game_net;

void ow_game_net_open(ow_game_net *net, const struct ow_game_config *cfg);
void ow_game_net_close(ow_game_net *net);

/* What an update of the game has to do after this */
enum {
    OW_GAME_NET_NOTHING = 0, /* there is no network game on, or nobody else can be in it, */
    OW_GAME_NET_WAITS   = 1, /* there is one, but not everybody has loaded it, */
    OW_GAME_NET_GOES_ON = 2  /* or it is on, and nothing can stop it (0x47A5B8, 0x4F8C53) */
};
int  ow_game_net_step(struct ow_game *game, ow_game_net *net, uint32_t dt_ms);

/* What a mission's file says about a network game: the kind of it, for how many, the options and the level of
 * technology (0x45C3F7 to 0x45C735). Returns -1 when there is none with that name, or it is not for several. */
int  ow_game_net_mission(struct ow_game *game, const char *mission, ow_room *out);

/* What the file of the room's mission calls it, or its name if it is not here */
void ow_game_net_title(struct ow_game *game, const ow_room *room, char *out, size_t cap);
/* The missions for several that there are, by their names: the game's own and those from others. Returns how many. */
uint32_t ow_game_net_missions(struct ow_game *game, char (*names)[OW_NET_NAME_CAP], uint32_t cap);

/* Opens a waiting room. The kind of game is the mission's own if mode is -1. The lobby is the usual one if lobby_url is
 * NULL, and with "" there is none: then the others come to this machine's address. Returns 0 or an ow_net_result, and
 * so does the next one. */
int  ow_game_net_host(struct ow_game *game, const char *mission, int mode, const char *lobby_url,
                      const char *name, const char *password);
/* The same for whoever wants to play a network mission alone: nobody else can come, and the game waits when he does. */
int  ow_game_net_alone(struct ow_game *game, const char *mission);
/* Goes to somebody else's. The address can be a lobby's or only that of his machine, like 192.168.1.5. */
int  ow_game_net_connect(struct ow_game *game, const char *signal_url, const char *callsign,
                         const char *password);
void ow_game_net_disconnect(struct ow_game *game);
/* What he puts on, OW_PEER_LOOKS_*, in this room and in the next one. The team is the room's. */
void ow_game_net_wear(struct ow_game *game, uint32_t looks);

/* A room that one can come to */
typedef struct ow_game_net_found {
    char     name[OW_NET_NAME_CAP], mission[OW_NET_NAME_CAP], mode[32];
    char     url[OW_NET_URL_CAP];
    uint32_t players, max_players;
    uint8_t  locked;  /* it wants a password, */
    uint8_t  playing; /* they play already, */
    uint8_t  close;   /* it is in this network and not from the lobby */
} ow_game_net_found;

/* All of them, those of this network first. It takes half a second, or longer when the lobby does not answer. Then
 * *lobby is not 0 but an ow_net_result. Returns how many. */
uint32_t ow_game_net_look(struct ow_game *game, ow_game_net_found *out, uint32_t cap, int *lobby);

/* The session (ow_net_session_json) and how the game stands, for a page or a test. Returns its length, or a negative
 * number when there is no room for it. */
int  ow_game_net_json(struct ow_game *game, char *out, size_t cap);

#ifdef __cplusplus
}
#endif

#endif /* OW_GAME_NET_H */
