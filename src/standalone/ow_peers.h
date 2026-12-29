#ifndef OW_PEERS_H
#define OW_PEERS_H

/* OpenOutwars: a network game by the original's own rules.
 *
 *   - 0x435C38, 0x472A78 the players of a network game        ow_peers_begin
 *   - 0x46E5C8 where somebody comes back to life              peers_start_point
 *   - 0x4DC56C reading all messages                           ow_peers_step
 *   - 0x467504 net_receive_player, a player's state           peers_state_comes
 *   - 0x457DF0 the events                                     peers_event_comes
 *   - 0x4673E0 the others' shots                              peers_shots
 *   - 0x466D50, 0x466E94 one's own state, and sending it      peers_own_state, peers_tell
 *   - 0x472728 player_net_hit, the points for it              ow_peers_hurt
 *   - 0x4732C0 player_revive                                  ow_peers_comes_back
 *   - 0x4573A8 the points of everybody, and the clock         peers_scores
 * What a game is about, and when it is over, is in ow_peers_rules.c.
 *
 * Every machine plays the whole mission and is in charge of one player, who
 * sits at it. Four times a second it tells the others how he stands and moves
 * (his state), and what he and it have done since then goes along with that. In between the
 * others move him on by themselves, as if he still held the same keys. Shots
 * fly on every machine, and each hurts only the player who sits there. What
 * there is one of (who has a flag or the ball, whom an assassin is after, what time it is)
 * the host decides, and says so in an event of its own.
 *
 * How the messages get from one to the other is somebody else's business:
 * ow_peers_receive takes them in and ow_peers_take hands them out. */

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct ow_sim;
struct ow_mis_mission;

#define OW_PEERS          8
#define OW_PEER_WEAPONS   6
#define OW_PEER_NAME_CAP  32

/* The first byte of a message says what it is, the second one the sort of an
 * event. The original's have a head besides, with a number and the time. */
#define OW_PEER_EVENT     0x11u
#define OW_PEER_STATE     0x22u
/* These two nobody else can say: DirectPlay does in the original, and here whoever carries the messages. */
#define OW_PEER_HOST      0x01u /* somebody is the host from now on (0x457C56), */
#define OW_PEER_GONE      0x05u /* or has left the game (0x457B6C) */

#define OW_PEER_STATE_SIZE  0x48u  /* up to what has happened */
#define OW_PEER_NEWS_CAP    0x204u /* and the most that this can take (0x4667B9) */
#define OW_PEER_MESSAGE_CAP (2u + OW_PEER_STATE_SIZE + OW_PEER_NEWS_CAP)

typedef struct ow_peer_message {
    int32_t  slot;   /* whose it is, or for one that goes out to whom: -1 for everybody */
    uint32_t size;
    uint8_t  bytes[OW_PEER_MESSAGE_CAP];
} ow_peer_message;

/* What somebody has put on (the word at +0x118 of his slot): his suit less one,
 * a woman's, five weapons of five bits each, and his team, 1 blue or 2 red */
#define OW_PEER_LOOKS_SUIT(looks)      ((int32_t)((looks) & 0xFu) + 1)
#define OW_PEER_LOOKS_WOMAN(looks)     ((int32_t)((looks) >> 4 & 1u))
#define OW_PEER_LOOKS_WEAPON(looks, k) ((int32_t)((looks) >> (5 + 5 * (k)) & 0x1Fu))
#define OW_PEER_LOOKS_TEAM(looks)      ((int32_t)((looks) >> 30))

/* What the host has chosen, bits of the word of rules. The low ones are numbers: one that goes with the
 * mission's sky (0 to 7), the minutes that it lasts and the points in tens that end it. A mission has its own
 * idea of the others (its options, docs/data-files.md). Bit 29 says that anybody may come, and nothing in a
 * mission asks for it. */
#define OW_PEER_RULE_MINUTES   8  /* eight bits, */
#define OW_PEER_RULE_POINTS    16 /* and eleven */
#define OW_PEER_RULE_COME_BACK 27 /* whoever dies comes back */
#define OW_PEER_RULE_PICKUPS   28 /* and so does whatever somebody has taken */
#define OW_PEER_RULE_RADAR     30 /* the radar shows the others, */
#define OW_PEER_RULE_NAMES     31 /* and their names are over them */

typedef struct ow_peers_setup {
    int32_t  own;               /* the slot of whoever sits at this machine, */
    int32_t  host;              /* and of whoever sits at the host */
    int32_t  mode;              /* ow_mp_mode */
    uint32_t rules;             /* the host's choice, a word of bits (docs/multiplayer.md) */
    int32_t  wings;             /* the key for the wings does something (0x71BE7C) */
    uint8_t  there[OW_PEERS];
    uint32_t looks[OW_PEERS];
    char     name[OW_PEERS][OW_PEER_NAME_CAP];
    uint32_t begun_ms;          /* what the machine's clock said when it had loaded the mission, */
    uint64_t clock_us;          /* and when everybody had. The first update is one step later */
    int32_t  has_victims;       /* an assassins' game: who is after whom has been settled already */
    int32_t  victim[OW_PEERS];
    uint32_t spawn_seed;        /* a body that is made begins the random numbers anew, with the time (0x42EB0B). A
                                   recording has something else for it, and 0 is none */
} ow_peers_setup;

/* What a game can be about: the flags of the two teams, and the ball (0x647578) */
enum { OW_PEER_BLUE, OW_PEER_RED, OW_PEER_BALL, OW_PEER_THINGS };
typedef struct ow_peer_thing {
    int32_t  exists;        /* the mission has one */
    int32_t  home[3], at[3];
    int16_t  ang[3];
    int32_t  falls;         /* how fast, and 0 when it does not */
    uint8_t  shown, solid;
    uint8_t  has[OW_PEERS]; /* +0x78 to +0x7A of a player: he goes about with it. */
    int32_t  who;           /* 0x528518 to 0x528520: he has got it, as the host says, or -1 */
    uint8_t  lies;          /* 0x71BCAC: it lies about somewhere, */
    uint64_t lies_ms;       /* 0x71BC8C: since then. Only the host looks */
} ow_peer_thing;

typedef struct ow_peers {
    ow_peers_setup set;
    /* He has left. Nobody sees him any more, but shots still end where he was (0x477B17), and in the lists of
     * players he stays (0x4F583C frees his place there and not what is in it): .set.there is still 1. */
    uint8_t  gone[OW_PEERS];
    uint8_t  state[OW_PEERS][OW_PEER_STATE_SIZE]; /* 0x71F398: everybody's last one, as it goes over the wire */
    uint8_t  told[OW_PEERS][OW_PEER_WEAPONS]; /* 0x720670: how many shots of each weapon he has told of, */
    uint8_t  kind[OW_PEERS][OW_PEER_WEAPONS]; /* 0x7206A0: which weapon that was, */
    uint8_t  seen[OW_PEERS][OW_PEER_WEAPONS]; /* 0x720640: and how many of them have left here */
    int16_t  aim[OW_PEERS][2];                /* 0x7206D0, 0x7206E0: whom his missiles are for. 1 for somebody, and his number */
    uint8_t  news[OW_PEER_NEWS_CAP];          /* what goes along with one's own next state, */
    uint32_t news_size;                       /* 0x7205F8 */
    int32_t  has_told;
    uint64_t told_ms;                         /* 0x720638: when that has gone last */
    int32_t  kills[OW_PEERS][OW_PEERS];       /* 0x656B4C: who has killed whom, */
    int32_t  damage[OW_PEERS][OW_PEERS];      /* 0x656C4C: and what his shots have done to him */
    int32_t  points[OW_PEERS];                /* 0x656D6C: what he has got otherwise */
    int32_t  over[OW_PEERS];                  /* 0x656D4C */
    int32_t  victim[OW_PEERS];                /* 0x71BC68: whom an assassin is after, as the host says, or -1, */
    int8_t   hunts[OW_PEERS];                 /* +0x461C: whom he goes after, */
    uint8_t  hunts_seen[OW_PEERS];            /* +0x462E: and that one has been alive since then */
    ow_peer_thing thing[OW_PEER_THINGS];
    int32_t  things[OW_PEER_THINGS], thing_count; /* in the order of the mission's list */
    uint8_t  in_base[2];                      /* +0x7B, +0x7C: whoever sits here stands in that team's */
    uint64_t leader_ms;                       /* since when nobody has said who leads (0x479EA5) */
    int32_t  pickup_ticks;                    /* 0x7210D4: since one has come back */
    int32_t  waits;                           /* +0x4630: he is dead, and comes back when he presses a key */
    uint64_t down_ms;                         /* 0x748500: since then */
    int32_t  view;                            /* 0x748510: how he saw the game before he died */
    uint64_t scores_ms;                       /* when all have heard the points last (0x4797C4), */
    int32_t  scores_sent;                     /* 0x71BE78: and how often */
    int32_t  latency_ms[OW_PEERS];            /* 0x71BE18: how long the answer to that has taken */
    int64_t  limit_us;                        /* 0xA03904: how long the mission may take, or 0 */
    int32_t  squeeze[3];                      /* 0x6488DC: there is one for everybody (ow_body_state.squeeze) */
    int      alone;                           /* nobody else can come, so what goes out is not kept */
    ow_peer_message *in, *out;                /* waiting, the oldest first */
    uint32_t in_count, in_cap, out_count, out_cap;
} ow_peers;

/* The players of a mission that has just been loaded. Returns -1 without a
 * network game: when somebody is not there, or there is no memory. */
int  ow_peers_begin(struct ow_sim *sim, const ow_peers_setup *set);
void ow_peers_end(struct ow_sim *sim);

/* What a mission's file says of a game in it (0x45C3F7 to 0x45C735): what it is about, one of ow_mp_mode, and
 * the rules, without a limit */
int32_t  ow_peers_mode_of(const struct ow_mis_mission *mis);
uint32_t ow_peers_rules_of(const struct ow_mis_mission *mis);

/* The same, for a network mission that somebody has loaded all by himself. He is the host, and has on what he
 * has on now. mode is another one than the mission's own, or -1. */
int  ow_peers_alone(struct ow_sim *sim, int32_t mode, const char *name);

/* What the game is about, for whoever sits here, when he has loaded the mission */
void ow_peers_opening(struct ow_sim *sim);

/* Whether the host's rules have it, one of OW_PEER_RULE_*. Without a network game they all are so. */
int  ow_peers_rule(const struct ow_sim *sim, int rule);

/* Somebody else sits at the machine that decides about him */
int  ow_peers_is_other(const struct ow_sim *sim, int slot);

/* A message of one of the others has come in, a state or an event. It is read in the next update. */
int  ow_peers_receive(struct ow_sim *sim, int32_t slot, const uint8_t *bytes, size_t size);

/* So is this: OW_PEER_HOST or OW_PEER_GONE. Whoever has left does not come back. */
int  ow_peers_hear(struct ow_sim *sim, int32_t slot, uint8_t what);

/* The oldest one that has to go out. Returns 0 when there is none. */
int  ow_peers_take(struct ow_sim *sim, ow_peer_message *out);

/* What a machine does before an update (0x479E8B): it tells its points from time to time, says who
 * leads, and the host looks after what lies about. */
void ow_peers_before(struct ow_sim *sim);

/* A part of that, which every picture has, also those while they wait for one another (0x47A30A):
 * the ball is a place to go to. */
void ow_peers_marks(struct ow_sim *sim);

/* The network's part of an update: between the key for the wings and the
 * players (0x43472A). */
void ow_peers_step(struct ow_sim *sim);

/* Before somebody's body ticks, and after it: which way two walls have last pressed anybody */
void ow_peers_squeeze(struct ow_sim *sim, int slot, int before);

/* What the player who sits here does and suffers, for the others to know. He has been hit
 * by a shot of by's (his own slot for what he does to himself, -1 for nobody's) with so many hit points before
 * and after it (0x472793), */
void ow_peers_hurt(struct ow_sim *sim, int by, int32_t before, int32_t after);
/* is about to die, and will see the game like this again afterwards (0x472071), */
void ow_peers_keep_view(struct ow_sim *sim);
/* has fallen out of the world (0x4710EA), */
void ow_peers_leaves(struct ow_sim *sim);
/* and dies of that, or has stayed outside of it for too long (0x470907, 0x4709C1), */
void ow_peers_lost(struct ow_sim *sim);
/* aims at somebody with that number among the actors, or at nobody (-1), */
void ow_peers_aims(struct ow_sim *sim, int32_t number);
/* fires, which the others count (0x467040, 0x46720C), */
void ow_peers_fires(struct ow_sim *sim, int mount, int32_t weapon);
/* touches a flag or the ball (0x430335), */
void ow_peers_touches(struct ow_sim *sim, int slot, int thing);
/* stands in a team's base or does not (0x42FF56), */
void ow_peers_base(struct ow_sim *sim, int slot, int team, int in);
/* lets go of what he carries, because he is dead (0x470D3B), */
void ow_peers_drops(struct ow_sim *sim);
/* or lies there: he can come back, or it is over for him (0x470D11). */
void ow_peers_down(struct ow_sim *sim);
/* The mission's script has ended it, because what the blue team has to do there is done, or cannot be done any more
 * (0x4857F8, 0x485973). It is up to nobody but two teams at war. */
void ow_peers_script_ends(struct ow_sim *sim, int done);
/* He comes back when he presses a key after two seconds (0x471200). */
void ow_peers_comes_back(struct ow_sim *sim, int any_key);

/* What happens here to what all have in common, and so to the others' as well: a structure breaks
 * (0x4265D8), a squad's member dies (0x4547DE), or somebody takes a pickup (0x46E17A). */
void ow_peers_breaks(struct ow_sim *sim, int32_t structure);
void ow_peers_kills(struct ow_sim *sim, int32_t type, int32_t actor);
void ow_peers_takes(struct ow_sim *sim, int32_t pickup);

/* The pickups come back one at a time, when the host's clock says so (0x46E01C). */
void ow_peers_pickups(struct ow_sim *sim);

/* After anybody's body has ticked: what he carries comes along (0x42B83E). */
void ow_peers_carries(struct ow_sim *sim, int slot);

/* Whom anybody goes after in an assassins' game (0x4744C8), and in the ball's game whom the player who
 * sits here is up against (0x474460) */
void ow_peers_hunts(struct ow_sim *sim, int slot);
void ow_peers_sides(struct ow_sim *sim);

/* What he has got, or a whole side (0x436BEC, 0x436E8C), and whether he leads: 1 alone, 2 with others (0x4367CC) */
int32_t ow_peers_score(const struct ow_sim *sim, int slot);
int32_t ow_peers_team_score(const struct ow_sim *sim, int side);
int     ow_peers_leads(const struct ow_sim *sim, int slot);

/* The columns of the table of points (0x43B944): his, or those of a whole side */
typedef struct ow_peer_points {
    int32_t goals, kills, damage, score;
} ow_peer_points;
void ow_peers_points(const struct ow_sim *sim, int slot, ow_peer_points *out);
void ow_peers_team_points(const struct ow_sim *sim, int side, ow_peer_points *out);

/* He shouts something, 1 to 9 or 0 (0x457488): the key that he has pressed along with Alt. Which clip that is, a man's
 * and a woman's, stands in a file of the game's (0x457750). */
#define OW_PEER_TAUNTS 10
void ow_peers_taunts(struct ow_sim *sim, int which);
void ow_peers_read_taunts(const char *text, int32_t clips[2][OW_PEER_TAUNTS]);

/* The recorder's fields, tools/emulate_network.py: the others (q), the points (b) and
 * the flags (g). Returns the length, or 0 if it does not fit. */
size_t ow_peers_text(const struct ow_sim *sim, char what, char *out, size_t cap);

#ifdef __cplusplus
}
#endif

#endif /* OW_PEERS_H */
