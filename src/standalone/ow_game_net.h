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
    int32_t  launch;            /* ready at once, and as a host launch with so many players. 0 for whoever has menus */
    uint32_t seed;

    char     mission[OW_NET_NAME_CAP]; /* the one that has been looked for, */
    uint8_t  hash[32];
    int      has;               /* it is there, */
    char     file[OW_NET_URL_CAP + OW_NET_NAME_CAP + 8]; /* not among the game's own but here, */
    uint32_t again_ms;          /* and otherwise it is looked for again after a while */
    int      fetched;           /* the lobby and the host have been asked */
} ow_game_net;

void ow_game_net_open(ow_game_net *net, const struct ow_game_config *cfg);
void ow_game_net_close(ow_game_net *net);

/* What an update of the game has to do after this */
enum {
    OW_GAME_NET_NOTHING = 0, /* there is no network game on, */
    OW_GAME_NET_WAITS   = 1, /* there is one, but not everybody has loaded it, */
    OW_GAME_NET_GOES_ON = 2  /* or it is on, and nothing can stop it (0x47A5B8, 0x4F8C53) */
};
int  ow_game_net_step(struct ow_game *game, ow_game_net *net, uint32_t dt_ms);

/* What a mission's file says about a network game: the kind of it, for how many, the options and the level of
 * technology (0x45C3F7 to 0x45C735). Returns -1 when there is none with that name, or it is not for several. */
int  ow_game_net_mission(struct ow_game *game, const char *mission, ow_room *out);

/* Opens a waiting room. What is not in game->game is as the mission's file has it if mode is -1. */
int  ow_game_net_host(struct ow_game *game, const char *mission, int mode, const char *lobby_url,
                      const char *name, const char *password);
int  ow_game_net_connect(struct ow_game *game, const char *signal_url, const char *callsign,
                         const char *password);
void ow_game_net_disconnect(struct ow_game *game);

/* The session (ow_net_session_json) and how the game stands, for a page or a test. Returns its length, or a negative
 * number when there is no room for it. */
int  ow_game_net_json(struct ow_game *game, char *out, size_t cap);

#ifdef __cplusplus
}
#endif

#endif /* OW_GAME_NET_H */
