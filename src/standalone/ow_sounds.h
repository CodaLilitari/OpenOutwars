#ifndef OW_SOUNDS_H
#define OW_SOUNDS_H

/* OpenOutwars: what is asked of the sounds.
 *
 *   - 0x4AE6B4 sound_play                   ow_sound, ow_sound_along (with AL set)
 *   - 0x4AE940 sound_stop_current           ow_sound_end
 *   - 0x4B6814                              ow_sound_number
 *   - 0x487A10 voice_play                   ow_sound_voice
 *   - 0x4D34F0 snd_stop                     ow_sound_hush
 *   - 0x4B5F28 sound_set_splash_state       ow_sounds_update
 *   - 0x4AE960 sound_frame, with what it calls. The music and the ambience are
 *     in ow_music.c                         ow_sounds_frame
 *   - 0x4AECC4, 0x4AEDCC, 0x4AEE20 and the four after it   ow_sound_near
 *   - 0x4AEC04 sound_event                  ow_sound_event
 *   - 0x4B6B40                              ow_sound_of_structure_ends
 *   - 0x4B63B4 sound_load_named             ow_sound_bank, ow_sounds_reset
 *
 * Whoever makes a sound in the original fills in a request (0xFA265C): the
 * number of the sound, a number of his own, how loud it is, and a place. Under
 * his number it can be moved along with him while it lasts, and ended before
 * its time, and the same one does not begin twice. The simulation writes its
 * requests down, in the original's order. Who plays them is
 * ow_audio_bridge.c. */

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct ow_sim;

#define OW_SOUNDS     256 /* the numbers of the sounds */
#define OW_SOUND_WHOS 512 /* and of those who make them, from OW_SOUND_NOBODY on */
#define OW_VOICE_FILE 48

enum { OW_SOUND_NOBODY = -1, OW_SOUND_AS_IT_IS = -1 };

typedef enum ow_sound_op {
    OW_SOUND_BEGINS = 0,
    OW_SOUND_GOES,       /* it is there now */
    OW_SOUND_ENDS
} ow_sound_op;

/* Somebody who comes by and is heard, if there is one */
typedef struct ow_sound_spot {
    int32_t there, at[3];
} ow_sound_spot;

enum { OW_SOUND_EMITTERS = 50, OW_SOUND_SPOTS = 8 };

/* Which sounds have begun that somebody could still move or end, and what the
 * level's own go by */
typedef struct ow_sounds {
    uint32_t begun[OW_SOUNDS][OW_SOUND_WHOS / 32];
    uint32_t updated; /* the requests of the last update; those after them are its picture's */
    ow_sound_spot left; /* what somebody has filled in and not asked for: where, */
    int32_t  left_who;  /* and whose it was */
    int32_t  next;    /* 0xF8C006: the number that the next shot gets */
    int32_t  wings;   /* 0xF8C2D0: the player had his wings out after the last update */
    int32_t  flame;   /* 0xF8C018: the flame that is nearest to the listener is there, */
    int32_t  flame_away, flame_at[3]; /* 0xF8C008: that far away */

    int32_t  level;      /* 0xF89DFC: which of the levels that have sounds of their own, or 0 */
    int32_t  ticks;      /* 0xF89C50 */
    ow_sound_spot near_by[OW_SOUND_SPOTS]; /* 0xF8C240 on: since the last frame, of each sort */
    uint8_t  sounded[OW_SOUND_EMITTERS];   /* 0xF89C74: a structure with an animation has just been heard */
    int32_t  machine;    /* 0xF89C3C: the picture that oasis02's machine showed */
    int32_t  lift, lift_was; /* 0xF89C69, 0xF89C6A: it hums, and did in the frame before */
    int32_t  calls, called;  /* 0xF8C1C9: what oasis6's script sets going, and 0xF89C7C how often it was heard */
    int32_t  comets, far;    /* 0xF8C1CA: they come down, and 0x52BBE0 the frames until one is heard far away */
    int32_t  humming;    /* 0xF89C6F: what jug01's script sets going */
    int32_t  generator;  /* 0xF89C73: rag02's stands */
    int32_t  sting;      /* 0xF8C23B: one of the sounds for a last fight has begun, or a rail car has come */
    float    fades;      /* 0xFA267C: how fast the last one faded */
} ow_sounds;

/* A mission begins. */
void ow_sounds_reset(struct ow_sim *sim);

/* A sound begins, at that place, or everywhere without one. volume: 0 to 99, or
 * OW_SOUND_AS_IT_IS. */
void ow_sound(struct ow_sim *sim, int32_t id, int32_t who, int32_t volume, const int32_t pos[3]);

/* A sound that goes with the music, and the volume of that, of 65,534 */
void ow_sound_of_music(struct ow_sim *sim, int32_t id, int32_t volume);

/* Whoever has begun it is there now. Nothing is written down for a sound that
 * has not begun under that number, or has been ended. OW_SOUND_NOBODY ends it
 * for everybody. */
void ow_sound_along(struct ow_sim *sim, int32_t id, int32_t who, const int32_t pos[3]);
void ow_sound_end(struct ow_sim *sim, int32_t id, int32_t who);

/* Somebody has filled in his number and his place, and then has not asked for
 * anything. Whoever asks next gets them, as far as he does not fill them in. */
void ow_sound_left(struct ow_sim *sim, int32_t who, const int32_t pos[3]);

/* A number for the sounds of a shot, from 0 to 249 and round again */
int32_t ow_sound_number(struct ow_sim *sim);

/* Somebody says number: up to 44 the player himself, from 50 on another, and
 * from OW_MARINE_LINES on a squadmate or the player for the squad. Only one
 * speaks at a time. */
void ow_sound_voice(struct ow_sim *sim, int32_t number);
void ow_sound_hush(struct ow_sim *sim);

/* The announcer of a network game speaks as well, from OW_NETWORK_LINES on */
enum {
    OW_NETWORK_LINES = 1000,
    OW_TAUNT_LINES   = 1100 /* and what players shout at each other: a man's, and a hundred further a woman's */
};
typedef enum ow_net_line {
    OW_NET_GAME_OVER, OW_NET_TIME_EXPIRED, OW_NET_SCORE_LIMIT, OW_NET_SOLE_SURVIVOR,
    OW_NET_FREE_FOR_ALL, OW_NET_RULES_ARE_SIMPLE, OW_NET_ASSASSIN, OW_NET_SEEK_AND_DESTROY, OW_NET_SMEAR,
    OW_NET_TEAM_WAR, OW_NET_CAPTURE, OW_NET_CAPTURE_FLAG, OW_NET_COMBAT_BALL, OW_NET_SHOOT_BALL,
    OW_NET_LETS_GO, OW_NET_PICK_IT_UP, OW_NET_BLUE_LEADS, OW_NET_RED_LEADS, OW_NET_HE_LEADS, OW_NET_SHE_LEADS,
    OW_NET_TARGET_TERMINATED, OW_NET_YOU_ARE_CYBORG, OW_NET_NEW_CYBORG, OW_NET_REGENERATED,
    OW_NET_BLUE_TAKEN, OW_NET_RED_TAKEN, OW_NET_BLUE_RETURNED, OW_NET_RED_RETURNED,
    OW_NET_BLUE_RECOVERED, OW_NET_RED_RECOVERED, OW_NET_BLUE_CAPTURED, OW_NET_RED_CAPTURED,
    OW_NET_BLUE_TEAM, OW_NET_RED_TEAM,
    OW_NET_YOU_WON, OW_NET_CONGRATULATIONS, OW_NET_YOU_WIN, OW_NET_YOU_LOSE,
    OW_NET_LINES
} ow_net_line;

/* The file of what a voice says, or 0 if there is none. she: the player is a
 * woman. */
int ow_voice_file(int32_t number, int she, char file[OW_VOICE_FILE]);

/* After an update, before the camera moves: the player's wings are heard as
 * they open and as they fold. */
void ow_sounds_update(struct ow_sim *sim);

/* The player's body, wherever somebody has carried it (0xF8C2C4) */
const int32_t *ow_sound_his_place(const struct ow_sim *sim);

/* A flame is at pos. After the update the nearest one is heard. */
void ow_sound_flame(struct ow_sim *sim, const int32_t pos[3]);

/* Somebody is at pos who is heard in the next frame if nobody of his sort is
 * nearer: a vehicle (0x56), a dropship (0x51), a strikecraft (0x55), the
 * Hydrans' (0x75, 0x57), a bolt of lightning (0x9C). Of the shredders (0x6F) it
 * is the nearest two. */
void ow_sound_near(struct ow_sim *sim, int32_t id, const int32_t pos[3]);

/* The script changes the music, or sets something going that is heard: 1 to 7 */
void ow_sound_event(struct ow_sim *sim, int mode);

/* A structure is destroyed, and with it whatever it has sounded like. id: -1 for
 * nothing. */
void ow_sound_of_structure_ends(struct ow_sim *sim, int32_t id);

/* The frame after an update, when the picture has gone through what moves: the
 * camera is where it is heard from, and then come the flame, the level's own
 * sounds and whoever has come by. */
void ow_sounds_frame(struct ow_sim *sim);

/* What the table at 0x52BE80 says of a sound: how many of it can be heard at
 * once, the distance up to which it is as loud as it can be (-1: it never
 * fades), and how fast it fades from there, in hundredths. bank and index: where
 * it is, in gry/oc.gry (0) or in a level's own bank. */
typedef struct ow_sound_info {
    int32_t most, fades, near_by;
} ow_sound_info;

const ow_sound_info *ow_sound_look_up(int32_t id, int32_t *bank, int32_t *index);

/* The bank of a level's own sounds, or NULL if it has none */
const char *ow_sound_bank(const char *level);

/* The requests of the last update, or of the picture after it, as text without
 * spaces: 41.0*67@1,2,3 is sound 0x41 of number 0, 67 loud, at that place, and
 * > or / before it says that it goes there or ends. "cmders/h_o1a" is a voice,
 * and "" hushes it. ; comes between two. Returns the length, or 0 when there is
 * none or not enough room. */
size_t ow_sound_text(const struct ow_sim *sim, int picture, char *out, size_t cap);

#ifdef __cplusplus
}
#endif

#endif /* OW_SOUNDS_H */
