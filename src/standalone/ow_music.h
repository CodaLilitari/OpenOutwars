#ifndef OW_MUSIC_H
#define OW_MUSIC_H

/* OpenOutwars: the music of a mission, which goes by what happens in it, and
 * what is to be heard all around him.
 *
 *   - 0x4B0480, the table that it fills, and 0x4B2B78    ow_music_begin, ow_music_menu
 *   - 0x4B35FC, which starts the disc
 *   - 0x4B5F18                                           ow_music_update
 *   - 0x4B5FCC, 0x4B6024, 0x4B60A0, 0x4B60F0             ow_music_enemy
 *   - 0x4AEC04 sound_event, as far as it is about music  ow_music_script
 *   - 0x4B3BA0 ambient_sound_tick, 0x4B5008 music_mission_tick   ow_music_frame
 *   - 0x4F8A98, the thread that waits for the disc
 *
 * A mission has up to six pieces of music and as many of ambience. One piece is
 * on the disc, the others are files that go round and round. All that is here
 * is which of them plays and how loud. Who plays them is ow_audio_bridge.c. */

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct ow_sim;

enum { OW_MUSIC_PIECES = 7, OW_MUSIC_AROUND = 6, OW_MUSIC_TRACKS = 32, OW_MUSIC_SAID = 24 };

/* How loud the music is that comes from files, of 65,534 (0xF8C230). The options have it. */
enum { OW_MUSIC_VOLUME = 0xBBBB };

/* What the pieces are for. The menus have some of their own under the same numbers. */
typedef enum ow_music_what {
    OW_MUSIC_NOT_YET = -1,
    OW_MUSIC_SILENCE = 0,
    OW_MUSIC_WINGS,
    OW_MUSIC_FIGHT,
    OW_MUSIC_CALM,
    OW_MUSIC_LAST = 5, /* the last fight */
    OW_MUSIC_TENSE = 6
} ow_music_what;
typedef enum ow_music_of_menus { OW_MUSIC_MENU = 1, OW_MUSIC_BRIEFING = 4, OW_MUSIC_CREDITS = 5, OW_MUSIC_SHIP = 6 } ow_music_of_menus;

typedef struct ow_music_piece {
    uint8_t     there;    /* +0x1C */
    int8_t      wait;     /* +8: so many frames before it begins, or -1 */
    int8_t      loud;     /* +0xB: 0 to 127 */
    int8_t      fade;     /* +0xC: 0 to 127, it changes in some missions */
    const char *file;     /* +0x10, or NULL: it is on the disc */
    uint32_t    from, to; /* +0x14, +0x18: track, minutes, seconds, frames, a byte each */
} ow_music_piece;

/* What a frame has done, for the recordings: */
typedef struct ow_music_word {
    char     of;   /* c the disc, w a file, a the ambience */
    char     does; /* + it begins, / it ends, * it is so loud */
    uint32_t from, to;
} ow_music_word;

typedef struct ow_music {
    int32_t  id;          /* 0xF8C096: which row of the table */
    uint8_t  missions;    /* 0xF8C098: it goes by what happens. In a network game one track goes round */
    uint8_t  fresh;       /* the mission has just begun, and nobody has read yet what that has set going */
    ow_music_piece piece[OW_MUSIC_PIECES];  /* 0xF8C09C */
    ow_music_piece around[OW_MUSIC_AROUND]; /* 0xF8C17C */
    int32_t  on_disc;     /* 0xF8C1F8: which piece that is */
    int32_t  now;         /* 0xF8C1D4: the piece that there is */
    int32_t  wants;       /* the one that there should be, in this frame. -1 when he is dead */
    int32_t  wait;        /* 0xF8C028: frames until the next one */
    uint8_t  told;        /* 0xF8C02C, the other way round: the change has been heard */
    int32_t  around_now;  /* 0xF8C1D0: what is around him, or -1 */

    /* what it goes by */
    int32_t  since;       /* 0xF89C48: ticks */
    int32_t  swell;       /* 0xF89C4C: ticks */
    int32_t  enemies[4];  /* 0xF8C1DC on: near him, nearer, very near, and those who see somebody */
    uint8_t  big, assassins, flyer; /* 0xF89C6C to 0xF89C6E: there are such ones, in this frame */
    int32_t  machines;    /* 0xF89C80: how many of the machines that hum are left, in this frame */
    int32_t  health;      /* 0xF8C1EC: in per cent */
    uint8_t  script[8];   /* what the script has asked for, 1 to 7 */
    int32_t  asked;       /* 0xF8C1C4: the same, in this frame, or -1 */
    uint8_t  since_then;  /* 0xF89C68, 0xF89C6B: what has changed a mission's music for good */
    uint8_t  back;        /* 0xF8C1CC */
    int32_t  wish;        /* 0xF8C2D8: the piece that a menu wants */
    uint8_t  fades;       /* 0xF8C238: how loud the piece is has changed, in this frame */
    uint8_t  stops;       /* 0xF89C72: the disc does not go on without being heard, in this frame */

    /* the disc's player */
    int32_t  lengths[OW_MUSIC_TRACKS]; /* of the tracks, in frames, 75 a second. 0: nobody knows */
    uint32_t disc_from, disc_to;
    uint8_t  disc_on;     /* it has been told to play that */
    int64_t  disc_us;     /* and when */
    uint8_t  looks;       /* somebody looks whether it is over, */
    int64_t  looked_us;   /* the last time then, or -1 */
    int32_t  plays;       /* 0xF89C44 */
    int64_t  began_us;    /* 0xF89C54 */
    int32_t  from_s, to_s; /* 0xF89C60, 0xF89C64 */

    /* what is to be heard, for whoever plays it. A number of starts that is another one says that it begins anew. */
    int32_t  file_now;    /* the piece that plays from a file, or -1 */
    int32_t  file_loud, around_loud; /* 0 to 127 */
    int32_t  disc_loud;              /* 0 to 0x7777 */
    uint32_t file_starts, disc_starts, around_starts;

    ow_music_word said[OW_MUSIC_SAID]; /* what the last frame has done */
    uint32_t says;
} ow_music;

/* A mission begins, and its music with it, or ends. */
void ow_music_begin(struct ow_sim *sim);

/* A frame of a menu, which wants that piece of the menus' own, or OW_MUSIC_SILENCE.
 * What a mission has left goes with the first one. */
void ow_music_menu(struct ow_sim *sim, int32_t piece);

/* The track of the disc that a mission plays to its end, or 0. Without its length,
 * in frames, 75 a second, that never comes. */
int32_t ow_music_whole_track(const struct ow_sim *sim);
void ow_music_track(struct ow_sim *sim, int32_t track, int32_t frames);

/* A place on the disc without its track, in frames */
int32_t ow_music_disc_frames(uint32_t place);

/* The length of a track in a file (music/TrackNN.ogg), or 0 */
int32_t ow_music_length(const uint8_t *ogg, size_t size);

/* The update is over: how he is. */
void ow_music_update(struct ow_sim *sim);

/* One of the enemies that have a target is away from the camera by that much and
 * cares for what is closer than range. kind: the class of its squad. sees: it sees
 * its target. */
void ow_music_enemy(struct ow_sim *sim, int32_t kind, int32_t away, int32_t range, int sees);

/* The script wants something of the music: 1 to 7. */
void ow_music_script(struct ow_sim *sim, int mode);

/* The frame after an update. */
void ow_music_frame(struct ow_sim *sim);

/* What the last frame has done, as text without spaces. Returns the length, or 0
 * when there is nothing or not enough room. */
size_t ow_music_text(const struct ow_sim *sim, char *out, size_t cap);

#ifdef __cplusplus
}
#endif

#endif /* OW_MUSIC_H */
