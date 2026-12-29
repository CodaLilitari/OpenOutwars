#ifndef OW_LOBBY_RELAY_H
#define OW_LOBBY_RELAY_H

/* OpenOutwars: a game that we host, as the lobby has it.
 *
 * A thread of its own asks the lobby whether somebody wants to come in, hands his offer on to our own
 * signalling at 127.0.0.1 and the answer back, so that no port has to be open. And it tells the lobby
 * every 12 seconds that the game is still there and what is being played, or it would vanish from the list.
 * There is none of this in a browser, which cannot be a host. */

#include "standalone/ow_net_proto.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ow_lobby_relay ow_lobby_relay;

/* What the list says about the game */
typedef struct ow_lobby_shown {
    char     mission[OW_NET_NAME_CAP];
    char     mode[32];
    uint32_t players, max_players;
    int      playing; /* the game is on, and whoever comes in has to wait */
} ow_lobby_shown;

/* For a game that ow_lobby_create_game has made. signal_port is where our own signalling listens, or 0 if
 * everybody comes there directly. Returns NULL if there is no memory or no thread. */
ow_lobby_relay *ow_lobby_relay_start(const char *lobby_url, const ow_lobby_created_game *game,
                                     uint16_t signal_port, const ow_lobby_shown *what);

/* Something of that has changed. The lobby hears of it within the next second. */
void ow_lobby_relay_show(ow_lobby_relay *relay, const ow_lobby_shown *what);

/* Waits for the thread, and takes the game out of the list */
void ow_lobby_relay_stop(ow_lobby_relay *relay);

#ifdef __cplusplus
}
#endif

#endif /* OW_LOBBY_RELAY_H */
