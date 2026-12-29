#ifndef OW_OGG_MUSIC_H
#define OW_OGG_MUSIC_H

#include <stddef.h>
#include <stdint.h>

#include "vfs/ow_vfs.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Outwars CD audio command codes matching ow_cd_audio_command (0x4F86C4)
 * plus Phase 3 track/volume control. */
typedef enum ow_cd_cmd {
    OW_CD_CMD_OPEN        = 0, /* Open CD music device & scan Track02..Track31 */
    OW_CD_CMD_PLAY_TRACK  = 1, /* Play selected track (arg > 0 selects track, else current) */
    OW_CD_CMD_PLAY_RANGE  = 2, /* Play track range (looping track/range) */
    OW_CD_CMD_RESUME      = 3, /* Resume paused playback */
    OW_CD_CMD_PAUSE       = 4, /* Pause playback */
    OW_CD_CMD_STOP        = 5, /* Stop playback & reset position */
    OW_CD_CMD_SEEK        = 6, /* Seek to track start (or arg ms) */
    OW_CD_CMD_UNMUTE      = 7, /* Resume/unmute (MCI door/audio compatibility) */
    OW_CD_CMD_CLOSE       = 8, /* Stop/close */
    OW_CD_CMD_STATUS      = 9, /* Poll status (returns ow_cd_status; handles auto-loop) */
    OW_CD_CMD_SET_LOOP    = 10,/* Extension: arg != 0 enables track looping */
    OW_CD_CMD_SET_VOLUME  = 11 /* Extension: arg in 0..100 sets music volume percent */
} ow_cd_cmd;

typedef enum ow_cd_status {
    OW_CD_STATUS_CLOSED  = 0,
    OW_CD_STATUS_STOPPED = 1,
    OW_CD_STATUS_PLAYING = 2,
    OW_CD_STATUS_PAUSED  = 3
} ow_cd_status;

#define OW_CD_FIRST_TRACK 2
#define OW_CD_LAST_TRACK  31

typedef struct ow_ogg_music ow_ogg_music;
struct ow_sound_pack;

/* Create/destroy OGG CD music player targeting `target_sample_rate` stereo float32.
 * Uses `vfs` (if non-NULL) to resolve `music/Track%02d.ogg`, and/or optional
 * `music_dir` override for direct `<music_dir>/Track%02d.ogg` lookup. */
int  ow_ogg_music_create(ow_ogg_music **out_music,
                         const ow_vfs *vfs,
                         const char *music_dir,
                         uint32_t target_sample_rate);
void ow_ogg_music_destroy(ow_ogg_music *m);

/* Another disc, or none: what plays from the one before ends. */
void ow_ogg_music_set_vfs(ow_ogg_music *m, const ow_vfs *vfs);

/* Borrow the mixer's optional replacement pack. Reset the current decoder. */
void ow_ogg_music_set_sound_pack(ow_ogg_music *m, struct ow_sound_pack *pack);

/* Execute an ow_cd_audio_command (0x4F86C4) operation.
 * Returns 0 on success (or ow_cd_status for OW_CD_CMD_STATUS), negative on error. */
int32_t ow_ogg_music_command(ow_ogg_music *m, uint32_t cmd, int32_t arg);

/* Explicit control helpers. */
int  ow_ogg_music_open(ow_ogg_music *m);
int  ow_ogg_music_play_track(ow_ogg_music *m, int32_t track_num, int loop);
/* From a place in a track on, in frames of the disc, 75 a second, for so many of
 * them, or to its end with 0. Then it stops. */
int  ow_ogg_music_play_from(ow_ogg_music *m, int32_t track_num, uint32_t from, uint32_t frames);
void ow_ogg_music_pause(ow_ogg_music *m);
void ow_ogg_music_resume(ow_ogg_music *m);
void ow_ogg_music_stop(ow_ogg_music *m);
void ow_ogg_music_set_volume(ow_ogg_music *m, float volume_0_to_1);
float ow_ogg_music_get_volume(const ow_ogg_music *m);
ow_cd_status ow_ogg_music_get_status(const ow_ogg_music *m);
int32_t ow_ogg_music_current_track(const ow_ogg_music *m);
int32_t ow_ogg_music_available_track_count(const ow_ogg_music *m);
uint32_t ow_ogg_music_source_sample_rate(const ow_ogg_music *m);
uint16_t ow_ogg_music_source_channels(const ow_ogg_music *m);

/* Pull up to `max_frames` stereo float32 frames at target_sample_rate
 * (volume already applied; resampled on-the-fly via SDL_AudioStream).
 * Returns number of frames written (0 if paused/stopped/closed). */
uint32_t ow_ogg_music_read_f32_stereo(ow_ogg_music *m,
                                      float *dst_interleaved,
                                      uint32_t max_frames);

#ifdef __cplusplus
}
#endif

#endif /* OW_OGG_MUSIC_H */
