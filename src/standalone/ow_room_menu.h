#ifndef OW_ROOM_MENU_H
#define OW_ROOM_MENU_H

/* OpenOutwars: the menus of a network game: the rooms that one can come to, the waiting room itself, what one can
 * have in it, and the points when a game is over. The session (ow_net_session.h) knows everything that is shown, so
 * this keeps only where somebody is and what he writes. It says what stands where on a page. The rest of the menus
 * (ow_shell.c) draws that and tells it what has been pressed. */

#include "standalone/ow_game_net.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- a page ---------------------------------------------------------------- */

#define OW_MENU_PAGE_W 600
#define OW_MENU_PAGE_H 440 /* with its title, down to 32, and its last line, from 418 */
#define OW_MENU_ITEMS  96

typedef enum ow_menu_look {
    OW_MENU_TEXT,  /* only written there */
    OW_MENU_BOX,   /* the frame of a list */
    OW_MENU_ROW,   /* a line of one, */
    OW_MENU_BUTTON /* or a button */
} ow_menu_look;

typedef enum ow_menu_ink { OW_INK_PLAIN, OW_INK_TITLE, OW_INK_QUIET, OW_INK_WARN, OW_INK_BLUE, OW_INK_RED, OW_INK_OFF } ow_menu_ink;

typedef struct ow_menu_item {
    int16_t x, y, w, h;
    uint8_t id;    /* what pressing it does, or 0 when it cannot be pressed */
    uint8_t look;  /* ow_menu_look */
    uint8_t ink;   /* ow_menu_ink */
    uint8_t turns; /* the right arrow brings the next one and the left arrow the one before */
    char    text[80];
} ow_menu_item;

typedef struct ow_menu_page {
    char         title[80], foot[80];
    int          count;
    ow_menu_item item[OW_MENU_ITEMS];
} ow_menu_page;

/* ---- the menus ---------------------------------------------------------------- */

typedef enum ow_room_menu_place {
    OW_ROOM_MENU_GAMES,   /* the rooms that there are, */
    OW_ROOM_MENU_ROOM,    /* the one that he is in, */
    OW_ROOM_MENU_ALLOWED, /* what one can have there, */
    OW_ROOM_MENU_POINTS   /* and how the last game has ended */
} ow_room_menu_place;

/* What can be pressed */
enum {
    OW_ROOM_MENU_NAME = 1, OW_ROOM_MENU_PASSWORD, OW_ROOM_MENU_LOBBY, OW_ROOM_MENU_ADDRESS, OW_ROOM_MENU_LOOK,
    OW_ROOM_MENU_OPEN, OW_ROOM_MENU_BACK, OW_ROOM_MENU_SAY, OW_ROOM_MENU_TO, OW_ROOM_MENU_ARMOURY, OW_ROOM_MENU_TEAM,
    OW_ROOM_MENU_READY, OW_ROOM_MENU_LAUNCH, OW_ROOM_MENU_LEAVE, OW_ROOM_MENU_HAVE,
    /* what the host chooses */
    OW_ROOM_MENU_MISSION, OW_ROOM_MENU_KIND, OW_ROOM_MENU_PLAYERS, OW_ROOM_MENU_MINUTES, OW_ROOM_MENU_SCORE,
    OW_ROOM_MENU_TECH, OW_ROOM_MENU_COME_BACK, OW_ROOM_MENU_PICKUPS, OW_ROOM_MENU_RADAR, OW_ROOM_MENU_NAMES,
    OW_ROOM_MENU_WINGS,
    OW_ROOM_MENU_GAME = 32, /* the first of eight rooms, */
    OW_ROOM_MENU_SEAT = 40, /* of eight seats, */
    OW_ROOM_MENU_BIT  = 48  /* and of the 24 things that one can have */
};

/* What the other menus have to do */
typedef enum ow_room_menu_wish {
    OW_ROOM_MENU_STAYS = 0,
    OW_ROOM_MENU_OUT,     /* the main menu, */
    OW_ROOM_MENU_ARMS,    /* the armoury, */
    OW_ROOM_MENU_ENTERS,  /* the room, or whatever this shows, */
    OW_ROOM_MENU_SOLO,    /* the missions for one, */
    OW_ROOM_MENU_PLAYS    /* and the game itself */
} ow_room_menu_wish;

enum { OW_ROOM_MENU_ROOMS = 8, OW_ROOM_MENU_MISSIONS = 64 };

typedef struct ow_room_menu {
    ow_room_menu_place place;
    ow_room_state      was;     /* the session's state the last time */
    int                alone;   /* nobody else can come to the room */
    int                focus;   /* where the keys are */
    int                typing;  /* what he writes into, or 0 */
    int                sure;    /* he has pressed it once. The second time it does what it says. */
    int                later;   /* it takes a while, so the page shows first that it goes on */
    int                wait;
    int                to_team; /* only they hear what he says */
    uint32_t           back;    /* so many lines ago is the last one that is shown */
    char               draft[OW_NET_CHAT_MAX_BYTES];
    char               password[OW_NET_NAME_CAP];
    char               address[OW_NET_URL_CAP];
    char               told[80];
    ow_game_net_found  room[OW_ROOM_MENU_ROOMS];
    uint32_t           rooms;
    char               missions[OW_ROOM_MENU_MISSIONS][OW_NET_NAME_CAP];
    uint32_t           mission_count;
    char               titled[OW_NET_NAME_CAP], title[48]; /* the mission's name, and what its file calls it */
} ow_room_menu;

/* The list of rooms */
void ow_room_menu_open(ow_room_menu *m, struct ow_game *game);
/* Once a frame. Returns where one has to be when the session has gone on. */
ow_room_menu_wish ow_room_menu_step(ow_room_menu *m, struct ow_game *game);
void ow_room_menu_shows(const ow_room_menu *m, struct ow_game *game, ow_menu_page *out);
/* Something is pressed. dir is -1 for the arrow back, and otherwise 1. */
ow_room_menu_wish ow_room_menu_press(ow_room_menu *m, struct ow_game *game, int id, int dir);
/* A key has gone down, a DIK code */
ow_room_menu_wish ow_room_menu_key(ow_room_menu *m, struct ow_game *game, uint8_t dik);
/* and this is what he has written. He does so if ow_room_menu.typing is not 0. */
void ow_room_menu_write(ow_room_menu *m, char c);

#ifdef __cplusplus
}
#endif

#endif /* OW_ROOM_MENU_H */
