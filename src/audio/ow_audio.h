#ifndef OW_AUDIO_H
#define OW_AUDIO_H

#include <stddef.h>
#include <stdint.h>

#include "audio/ow_gry_bank.h"
#include "audio/ow_msadpcm.h"
#include "audio/ow_ogg_music.h"
#include "audio/ow_qmixer_math.h"
#include "audio/ow_sound_pack.h"
#include "phase3/ow_phase3_abi.h"
#include "vfs/ow_vfs.h"

#ifdef __cplusplus
extern "C" {
#endif

#define OW_AUDIO_MIX_RATE       44100u /* as the disc has it, and twice what the game has */
#define OW_AUDIO_MIX_CHANNELS   2u
#define OW_AUDIO_MAX_BANKS      2u

typedef struct ow_audio_config {
    const ow_vfs *vfs;           /* Optional VFS for .gry, voices, and music/TrackNN.ogg */
    const char   *sfx_dump_dir;  /* Optional OW_SFX_DUMP_DIR */
    const char   *sfx_pack_dir;  /* Optional OW_SFX_PACK_DIR */
    const char   *music_dir;     /* Optional OW_MUSIC_DIR */
    uint32_t      mix_rate;      /* 44,100 frames a second, or 22,050 or another multiple of that */
    int           open_device;   /* 1 = open SDL3 playback stream, 0 = offline mixer only */
    int           start_paused;  /* 1 = keep SDL3 device stream paused (for deterministic tests) */
    int           limit_mix;      /* 1 = stereo lookahead, 135 output frames of latency */
} ow_audio_config;

typedef struct ow_audio_ctx ow_audio_ctx;

void ow_audio_config_defaults(ow_audio_config *cfg);

int  ow_audio_create(ow_audio_ctx **out_ctx, const ow_audio_config *cfg);
void ow_audio_destroy(ow_audio_ctx *ctx);

/* The folder that files come from from now on, or NULL. It has to stay for as long. What
 * plays from the one before ends, and its banks are gone. */
void ow_audio_set_vfs(ow_audio_ctx *ctx, const ow_vfs *vfs);

/* Control live SDL3 playback device pause state (no-op if offline mixer). */
void ow_audio_set_device_paused(ow_audio_ctx *ctx, int paused);
int  ow_audio_device_is_open(const ow_audio_ctx *ctx);

/* How loud all of it is, 0 to 1 */
void ow_audio_set_loud(ow_audio_ctx *ctx, float loud);

/* .gry SFX bank management (slot 0 = common oc.gry, slot 1 = mission bank). */
int  ow_audio_load_gry_bank(ow_audio_ctx *ctx, uint32_t bank_slot, const char *rel_or_os_path);
int  ow_audio_load_gry_bank_memory(ow_audio_ctx *ctx, uint32_t bank_slot,
                                   const uint8_t *data, size_t size, const char *name);
void ow_audio_unload_gry_bank(ow_audio_ctx *ctx, uint32_t bank_slot);
const ow_gry_bank *ow_audio_get_gry_bank(const ow_audio_ctx *ctx, uint32_t bank_slot);
const ow_sound_buffer *ow_audio_get_gry_wave_buffer(const ow_audio_ctx *ctx,
                                                    uint32_t bank_slot,
                                                    uint32_t wave_idx);

/* 3D QMixer channel operations (matching #20 seam). */
void    ow_audio_refresh_listener(ow_audio_ctx *ctx, const ow_p3_listener *listener);
int32_t ow_audio_start_packet(ow_audio_ctx *ctx, const ow_p3_sound_packet *pkt);
void    ow_audio_update_packet(ow_audio_ctx *ctx, const ow_p3_sound_packet *pkt);
void    ow_audio_stop_packet(ow_audio_ctx *ctx, const ow_p3_sound_packet *pkt);
void    ow_audio_flush_channels(ow_audio_ctx *ctx, int32_t channel);
int32_t ow_audio_available_channels(const ow_audio_ctx *ctx);
/* Whether anything of the packet that began with that logical_ch is still
 * heard (0x4D1BD0), as of the last refresh. */
int     ow_audio_channel_is_active(const ow_audio_ctx *ctx, int32_t logical_ch);

/* 2D voice / ambient slots (50 slots). */
int32_t ow_audio_voice_load(ow_audio_ctx *ctx, const char *rel_or_os_path, int32_t slot_id);
int32_t ow_audio_voice_load_pcm16(ow_audio_ctx *ctx, const ow_pcm16 *pcm,
                                  const char *origin_label, int32_t slot_id);
int32_t ow_audio_voice_play(ow_audio_ctx *ctx, int32_t slot_id);
void    ow_audio_voice_stop(ow_audio_ctx *ctx);
void    ow_audio_voice_free(ow_audio_ctx *ctx, int32_t slot_index);
int32_t ow_audio_voice_is_done(const ow_audio_ctx *ctx);
const ow_sound_buffer *ow_audio_get_voice_buffer(const ow_audio_ctx *ctx, int32_t slot_id);

/* OGG CD music (ow_cd_audio_command 0x4F86C4). */
int32_t ow_audio_cd_command(ow_audio_ctx *ctx, uint32_t cmd, int32_t track_or_arg);
/* The same from a place in a track on, in frames, 75 a second, for so many of them
 * or, with 0, to its end; and how loud it is, 0 to 1. */
int     ow_audio_disc_play(ow_audio_ctx *ctx, int32_t track, uint32_t from, uint32_t frames);
void    ow_audio_disc_loud(ow_audio_ctx *ctx, float loud);

/* Two files play beside the sounds, each for itself: one of the music, and what is
 * to be heard all around. One with a single side is heard straight ahead. */
typedef enum ow_audio_file { OW_AUDIO_FILE_MUSIC, OW_AUDIO_FILE_AROUND, OW_AUDIO_FILES } ow_audio_file;
int     ow_audio_file_play(ow_audio_ctx *ctx, ow_audio_file which, const char *rel_path, int loops);
void    ow_audio_file_stop(ow_audio_ctx *ctx, ow_audio_file which);
void    ow_audio_file_loud(ow_audio_ctx *ctx, ow_audio_file which, float loud);
int     ow_audio_file_is_playing(const ow_audio_ctx *ctx, ow_audio_file which);
ow_ogg_music *ow_audio_music(ow_audio_ctx *ctx);

/* Sound pack stats (dump / replace / fallback counters). */
void ow_audio_get_pack_stats(const ow_audio_ctx *ctx, ow_sound_pack_stats *out_stats);

/* Deterministically mix `num_frames` stereo float32 frames (at mix_rate) into
 * `out_stereo_f32` (2 * num_frames floats), advancing active 3D channels,
 * 2D voice slots, and OGG CD music. Thread-safe with SDL audio callback. */
void ow_audio_mix_frames(ow_audio_ctx *ctx, float *out_stereo_f32, uint32_t num_frames);

/* Populate the Phase 3 ABI audio vtable (ow_p3_audio_api). */
void ow_sdl3_audio_configure_singleton(const ow_audio_config *cfg);
void ow_sdl3_audio_get_singleton_stats(ow_sound_pack_stats *out_stats);
void ow_sdl3_audio_fill_api(ow_p3_audio_api *out_api);

#ifdef __cplusplus
}
#endif

#endif /* OW_AUDIO_H */
