#ifndef OW_PEERS_INT_H
#define OW_PEERS_INT_H

/* OpenOutwars: what ow_peers.c (the messages) and ow_peers_rules.c (what a game is about) have in common */

#include "standalone/ow_peers.h"
#include "standalone/ow_sim.h"

/* The sorts of an event */
enum {
    PEER_DIED        = 0x09, /* who did it, and the points for it. It is the dead one who tells */
    PEER_POINTS      = 0x0A, /* somebody gets so many, for what, and his team */
    PEER_ASKS_VICTIM = 0x0B,
    PEER_VICTIM      = 0x0C, /* whose victim is who */
    PEER_ASKS_FLAG   = 0x0D, /* somebody has touched the flag of that team, */
    PEER_FLAG_TAKEN  = 0x0E, /* and somebody has it now, or nobody */
    PEER_FLAG_HOME   = 0x0F,
    PEER_FLAG_FALLS  = 0x10,
    PEER_RED_WON     = 0x12, /* somebody has brought the red flag home, */
    PEER_BLUE_WON    = 0x13, /* or the blue one */
    PEER_ASKS_BALL   = 0x15,
    PEER_BALL_TAKEN  = 0x16,
    PEER_BALL_HOME   = 0x17,
    PEER_BALL_FALLS  = 0x18,
    PEER_TAUNT       = 0x1D,
    PEER_SCORES      = 0x22, /* the points of whoever tells, and the host's clock */
    PEER_HEARD       = 0x23
};

/* ow_peers.c */
uint64_t peers_now_ms(const ow_sim *sim);
int      peers_is_there(const ow_sim *sim, int32_t slot);
int      peers_has_teams(const ow_peers *ps);
int32_t  peers_team(const ow_peers *ps, int32_t slot); /* 0 blue, 1 red (0x4F5E5C) */
/* An event for everybody, or NULL when there is no room for it */
ow_peer_message *peers_send(ow_peers *ps, uint8_t sort, int32_t d1, int32_t d2, int32_t d3, int32_t d4);
/* Whatever the others say comes from outside. A place can be anywhere that a level could reach, */
int      peers_place(const int32_t at[3]);
/* and a sum goes over the end and on from the other one, as it does there */
static inline int32_t peers_plus(int32_t a, int32_t b) { return (int32_t)((uint32_t)a + (uint32_t)b); }
static inline void peers_add(int32_t *sum, int32_t more) { *sum = peers_plus(*sum, more); }
/* Everybody reads a line of owres.dll, in which %1 to %3 stand for something (0x471C2C) */
void     peers_say(ow_sim *sim, uint32_t id, const char *a, const char *b, const char *c);
/* a line about somebody: his number and his name, and perhaps something else */
void     peers_say_of(ow_sim *sim, uint32_t id, int slot, const char *other);

/* ow_peers_rules.c */
void     peers_rules_begin(ow_sim *sim);
void     peers_rules_watch(ow_sim *sim);  /* before an update */
void     peers_rules_step(ow_sim *sim);   /* in it, after the messages */
void     peers_rules_event(ow_sim *sim, int slot, uint8_t sort, const int32_t v[4]);
void     peers_rules_gone(ow_sim *sim, int slot); /* somebody leaves the game */

#endif /* OW_PEERS_INT_H */
