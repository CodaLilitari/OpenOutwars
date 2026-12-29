#include "audio/ow_audio.h"
#include "audio/ow_peak_limiter.h"
#include "audio/ow_side_filter.h"
#include "audio/ow_wav_stream.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct ow_loaded_bank {
    int              loaded;
    ow_gry_bank      bank;
    ow_sound_buffer *wave_bufs; /* num_waves mono float32 buffers @ mix_rate */
    uint32_t         wave_count;
} ow_loaded_bank;

typedef struct ow_channel_voice {
    int      playing;
    int      finished;
    int      loop;
    uint32_t bank_slot;
    uint32_t wave_idx;
    int16_t  base_vol;
    int16_t  entry_scale;
    uint32_t cursor;
    float    place[3]; /* in the library's measure */
    float    loud;     /* as the program has it, before the library's part */
    float    now[OW_QMIX_WAYS], then[OW_QMIX_WAYS]; /* how much of it takes which way, and soon will, */
    uint32_t until;    /* after so many frames */
} ow_channel_voice;

/* How a sound on that channel fades with its distance. The program tells the library
 * only for most sounds, and then it stays. */
typedef struct ow_channel_map {
    float near_by, fades;
} ow_channel_map;

typedef struct ow_2d_voice {
    int             loaded;
    int32_t         slot_id;
    int             playing;
    uint32_t        cursor;
    float           level;  /* what the library makes of it: 0.7 on each side for one channel, straight ahead */
    float           volume;
    ow_sound_buffer buf; /* Stereo float32 @ mix_rate */
} ow_2d_voice;

/* What plays round and round beside the sounds */
typedef struct ow_file_voice {
    ow_wav_stream *stream;
    float          level; /* as for a voice */
    float          loud;
} ow_file_voice;

struct ow_audio_ctx {
    const ow_vfs    *vfs;
    uint32_t         mix_rate;
    int              sdl_audio_inited;
    SDL_AudioStream *device_stream;
    SDL_Mutex       *lock;

    ow_sound_pack   *pack;
    ow_ogg_music    *music;
    ow_file_voice    files[OW_AUDIO_FILES];
    float            loud;

    ow_loaded_bank   banks[OW_AUDIO_MAX_BANKS];
    ow_qmix_pool     pool;
    ow_p3_listener   pending_listener;
    int              has_pending_listener;

    ow_channel_voice ch_voices[OW_QMIX_MAX_3D_CHANNELS];
    ow_channel_map   ch_maps[OW_QMIX_MAX_3D_CHANNELS];
    ow_side_filter   far_side[2]; /* to the left ear and to the right one */
    ow_2d_voice      voices_2d[OW_QMIX_MAX_2D_SLOTS];
    int32_t          active_voice_idx;
    int              limit_mix;
    ow_peak_limiter  limiter;
};

void ow_audio_config_defaults(ow_audio_config *cfg)
{
    if (!cfg) {
        return;
    }
    memset(cfg, 0, sizeof(*cfg));
    cfg->mix_rate     = OW_AUDIO_MIX_RATE;
    cfg->open_device  = 1;
    cfg->start_paused = 0;
}

static void unload_bank_locked(ow_audio_ctx *ctx, uint32_t bank_slot)
{
    uint32_t i;
    ow_loaded_bank *lb;

    if (bank_slot >= OW_AUDIO_MAX_BANKS) {
        return;
    }
    /* Stop any 3D channels currently referencing this bank */
    for (i = 0; i < OW_QMIX_MAX_3D_CHANNELS; ++i) {
        if (ctx->ch_voices[i].playing && ctx->ch_voices[i].bank_slot == bank_slot) {
            memset(&ctx->ch_voices[i], 0, sizeof(ctx->ch_voices[i]));
            ctx->pool.records[i].id      = -1;
            ctx->pool.records[i].key     = -1;
            ctx->pool.records[i].logical = -1;
            ctx->pool.records[i].sub     = -1;
            ctx->pool.available++;
        }
    }

    lb = &ctx->banks[bank_slot];
    if (lb->wave_bufs) {
        for (i = 0; i < lb->wave_count; ++i) {
            ow_sound_buffer_free(&lb->wave_bufs[i]);
        }
        free(lb->wave_bufs);
    }
    ow_gry_bank_free(&lb->bank);
    memset(lb, 0, sizeof(*lb));
}

enum { CHUNK_FRAMES = 512 };

/* The next frames of a sound, straight to the ears and into what goes through the filters */
static void mix_channel_locked(ow_channel_voice *cv, const ow_sound_buffer *sb, float *out_stereo_f32,
                               float far_side[2][CHUNK_FRAMES], uint32_t num_frames)
{
    const float each = cv->until > 0u ? 1.0f / (float)cv->until : 0.0f;
    float by[OW_QMIX_WAYS];
    uint32_t f, k;
    for (k = 0; k < OW_QMIX_WAYS; ++k) {
        by[k] = (cv->then[k] - cv->now[k]) * each;
    }
    for (f = 0; f < num_frames; ++f) {
        float sample;
        if (cv->cursor >= sb->frame_count) {
            if (!cv->loop) {
                cv->playing  = 0;
                cv->finished = 1;
                return;
            }
            cv->cursor = 0u;
        }
        if (sb->channels == 1u) {
            sample = sb->samples[cv->cursor];
        } else {
            sample = 0.5f * (sb->samples[cv->cursor * 2u + 0u] + sb->samples[cv->cursor * 2u + 1u]);
        }
        cv->cursor++;
        out_stereo_f32[f * 2u + 0u] += sample * cv->now[OW_QMIX_LEFT];
        out_stereo_f32[f * 2u + 1u] += sample * cv->now[OW_QMIX_RIGHT];
        far_side[0][f] += sample * cv->now[OW_QMIX_FAR_LEFT];
        far_side[1][f] += sample * cv->now[OW_QMIX_FAR_RIGHT];
        if (cv->until > 0u) {
            cv->until--;
            for (k = 0; k < OW_QMIX_WAYS; ++k) {
                cv->now[k] = cv->until > 0u ? cv->now[k] + by[k] : cv->then[k];
            }
        }
    }
}

static void mix_channels_locked(ow_audio_ctx *ctx, float *out_stereo_f32, uint32_t num_frames)
{
    float far_side[2][CHUNK_FRAMES];
    uint32_t i;
    memset(far_side, 0, sizeof(far_side));
    for (i = 0; i < OW_QMIX_MAX_3D_CHANNELS; ++i) {
        ow_channel_voice *cv = &ctx->ch_voices[i];
        const ow_loaded_bank *lb = cv->bank_slot < OW_AUDIO_MAX_BANKS ? &ctx->banks[cv->bank_slot] : NULL;
        if (!cv->playing || cv->finished) {
            continue;
        }
        if (!lb || !lb->loaded || cv->wave_idx >= lb->wave_count || !lb->wave_bufs[cv->wave_idx].samples ||
            lb->wave_bufs[cv->wave_idx].frame_count == 0u) {
            cv->playing  = 0;
            cv->finished = 1;
            continue;
        }
        mix_channel_locked(cv, &lb->wave_bufs[cv->wave_idx], out_stereo_f32, far_side, num_frames);
    }
    for (i = 0; i < 2u; ++i) {
        ow_side_filter_run(&ctx->far_side[i], far_side[i], out_stereo_f32 + i, num_frames);
    }
}

static void mix_frames_locked(ow_audio_ctx *ctx, float *out_stereo_f32, uint32_t num_frames)
{
    uint32_t i, f;

    memset(out_stereo_f32, 0, (size_t)num_frames * 2u * sizeof(float));

    /* 1. The sounds of up to 20 channels that come from somewhere */
    for (f = 0; f < num_frames; f += CHUNK_FRAMES) {
        mix_channels_locked(ctx, out_stereo_f32 + 2u * f, num_frames - f < CHUNK_FRAMES ? num_frames - f : CHUNK_FRAMES);
    }

    /* 2. Mix active 2D voice / ambient slots */
    for (i = 0; i < OW_QMIX_MAX_2D_SLOTS; ++i) {
        ow_2d_voice *v = &ctx->voices_2d[i];
        if (!v->loaded || !v->playing || !v->buf.samples || v->buf.frame_count == 0u) {
            continue;
        }
        for (f = 0; f < num_frames; ++f) {
            if (v->cursor >= v->buf.frame_count) {
                v->playing = 0;
                if (ctx->active_voice_idx == (int32_t)i) {
                    ctx->active_voice_idx = -1;
                }
                break;
            }
            if (v->buf.channels == 2u) {
                out_stereo_f32[f * 2u + 0u] += v->buf.samples[v->cursor * 2u + 0u] * v->volume;
                out_stereo_f32[f * 2u + 1u] += v->buf.samples[v->cursor * 2u + 1u] * v->volume;
            } else {
                float s = v->buf.samples[v->cursor] * v->volume;
                out_stereo_f32[f * 2u + 0u] += s;
                out_stereo_f32[f * 2u + 1u] += s;
            }
            v->cursor++;
        }
    }

    /* 3. The music and the ambience that come from files */
    for (i = 0; i < (uint32_t)OW_AUDIO_FILES; ++i) {
        ow_file_voice *fv = &ctx->files[i];
        float chunk[512 * 2];
        uint32_t done = 0u;
        while (fv->stream != NULL && done < num_frames) {
            const uint32_t step = num_frames - done > 512u ? 512u : num_frames - done;
            const uint32_t got = ow_wav_stream_read(fv->stream, chunk, step);
            for (f = 0; f < got * 2u; ++f) {
                out_stereo_f32[done * 2u + f] += chunk[f] * fv->level * fv->loud;
            }
            done += got;
            if (got < step) {
                ow_wav_stream_close(fv->stream);
                fv->stream = NULL;
            }
        }
    }

    /* 4. Mix streaming OGG CD music */
    if (ctx->music && ow_ogg_music_get_status(ctx->music) == OW_CD_STATUS_PLAYING) {
        float music_chunk[512 * 2];
        uint32_t done = 0u;
        while (done < num_frames) {
            uint32_t step = num_frames - done;
            uint32_t got;
            if (step > 512u) {
                step = 512u;
            }
            got = ow_ogg_music_read_f32_stereo(ctx->music, music_chunk, step);
            if (got == 0u) {
                break;
            }
            for (f = 0; f < got; ++f) {
                out_stereo_f32[(done + f) * 2u + 0u] += music_chunk[f * 2u + 0u];
                out_stereo_f32[(done + f) * 2u + 1u] += music_chunk[f * 2u + 1u];
            }
            done += got;
        }
    }

    /* 5. A voice, a score and several effects can clip even when each
     * has safe peaks. Limit their sum before any hard clipping. Keep the
     * original mixer and its zero latency unless explicitly enabled. */
    if (ctx->limit_mix) {
        for (f = 0; f < num_frames * 2u; ++f) out_stereo_f32[f] *= ctx->loud;
        ow_peak_limiter_process(&ctx->limiter, out_stereo_f32, num_frames);
        return;
    }
    for (f = 0; f < num_frames * 2u; ++f) {
        out_stereo_f32[f] *= ctx->loud;
        if (out_stereo_f32[f] >  1.0f) out_stereo_f32[f] =  1.0f;
        if (out_stereo_f32[f] < -1.0f) out_stereo_f32[f] = -1.0f;
    }
}

static void SDLCALL sdl_audio_callback(void *userdata, SDL_AudioStream *stream,
                                       int additional_amount, int total_amount)
{
    ow_audio_ctx *ctx = (ow_audio_ctx *)userdata;
    float chunk[512 * 2];
    int bytes_left = additional_amount;

    (void)total_amount;
    if (!ctx || !stream || bytes_left <= 0) {
        return;
    }

    while (bytes_left > 0) {
        int frames = bytes_left / (int)(2u * sizeof(float));
        if (frames <= 0) {
            break;
        }
        if (frames > 512) {
            frames = 512;
        }
        SDL_LockMutex(ctx->lock);
        mix_frames_locked(ctx, chunk, (uint32_t)frames);
        SDL_UnlockMutex(ctx->lock);

        SDL_PutAudioStreamData(stream, chunk, frames * (int)(2u * sizeof(float)));
        bytes_left -= frames * (int)(2u * sizeof(float));
    }
}

int ow_audio_create(ow_audio_ctx **out_ctx, const ow_audio_config *cfg)
{
    ow_audio_config def;
    const ow_audio_config *c;
    ow_audio_ctx *ctx;
    int i;

    if (!out_ctx) {
        return -1;
    }
    *out_ctx = NULL;

    if (cfg) {
        c = cfg;
    } else {
        ow_audio_config_defaults(&def);
        c = &def;
    }

    ctx = (ow_audio_ctx *)calloc(1u, sizeof(*ctx));
    if (!ctx) {
        return -1;
    }
    ctx->vfs              = c->vfs;
    ctx->loud             = 1.0f;
    ctx->limit_mix        = c->limit_mix;
    if (ctx->limit_mix) ow_peak_limiter_init(&ctx->limiter);
    ctx->mix_rate         = (c->mix_rate > 0u) ? c->mix_rate : OW_AUDIO_MIX_RATE;
    ctx->active_voice_idx = -1;
    ow_qmix_pool_init(&ctx->pool);
    for (i = 0; i < 2; ++i) {
        if (ow_side_filter_init(&ctx->far_side[i], i, ctx->mix_rate) != 0) {
            free(ctx);
            return -1;
        }
    }
    for (i = 0; i < (int)OW_QMIX_MAX_3D_CHANNELS; ++i) { /* as the library has it at first */
        ctx->ch_maps[i].near_by = 1.0f;
        ctx->ch_maps[i].fades   = 1.0f;
    }

    /* Default master_vol to full (65534 -> master_half = 32767) until game refreshes */
    ctx->pool.listener.master_vol = 65534;
    ctx->pending_listener.master_vol = 65534;
    ctx->pending_listener.basis[0] = 4096;
    ctx->pending_listener.basis[4] = 4096;
    ctx->pending_listener.basis[8] = 4096;
    ctx->has_pending_listener = 1;

    ctx->lock = SDL_CreateMutex();
    if (!ctx->lock) {
        free(ctx);
        return -1;
    }

    if (ow_sound_pack_create(&ctx->pack, c->sfx_dump_dir, c->sfx_pack_dir,
                             ctx->mix_rate) != 0) {
        SDL_DestroyMutex(ctx->lock);
        free(ctx);
        return -1;
    }

    if (ow_ogg_music_create(&ctx->music, c->vfs, c->music_dir, ctx->mix_rate) != 0) {
        ow_sound_pack_destroy(ctx->pack);
        SDL_DestroyMutex(ctx->lock);
        free(ctx);
        return -1;
    }

    ow_ogg_music_set_sound_pack(ctx->music, ctx->pack);

    if (c->open_device) {
        SDL_AudioSpec spec;
        if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
            ow_ogg_music_destroy(ctx->music);
            ow_sound_pack_destroy(ctx->pack);
            SDL_DestroyMutex(ctx->lock);
            free(ctx);
            return -1;
        }
        ctx->sdl_audio_inited = 1;

        spec.format   = SDL_AUDIO_F32;
        spec.channels = (int)OW_AUDIO_MIX_CHANNELS;
        spec.freq     = (int)ctx->mix_rate;

        ctx->device_stream = SDL_OpenAudioDeviceStream(
            SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, sdl_audio_callback, ctx);
        if (!ctx->device_stream) {
            SDL_QuitSubSystem(SDL_INIT_AUDIO);
            ow_ogg_music_destroy(ctx->music);
            ow_sound_pack_destroy(ctx->pack);
            SDL_DestroyMutex(ctx->lock);
            free(ctx);
            return -1;
        }
        if (!c->start_paused) {
            (void)SDL_ResumeAudioStreamDevice(ctx->device_stream);
        }
    }

    *out_ctx = ctx;
    return 0;
}

void ow_audio_destroy(ow_audio_ctx *ctx)
{
    uint32_t i;
    if (!ctx) {
        return;
    }
    if (ctx->device_stream) {
        SDL_DestroyAudioStream(ctx->device_stream);
        ctx->device_stream = NULL;
    }
    if (ctx->sdl_audio_inited) {
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        ctx->sdl_audio_inited = 0;
    }

    SDL_LockMutex(ctx->lock);
    for (i = 0; i < OW_AUDIO_MAX_BANKS; ++i) {
        unload_bank_locked(ctx, i);
    }
    for (i = 0; i < OW_QMIX_MAX_2D_SLOTS; ++i) {
        ow_sound_buffer_free(&ctx->voices_2d[i].buf);
    }
    for (i = 0; i < (uint32_t)OW_AUDIO_FILES; ++i) {
        ow_wav_stream_close(ctx->files[i].stream);
        ctx->files[i].stream = NULL;
    }
    SDL_UnlockMutex(ctx->lock);

    ow_ogg_music_destroy(ctx->music);
    ow_sound_pack_destroy(ctx->pack);
    SDL_DestroyMutex(ctx->lock);
    free(ctx);
}

void ow_audio_set_vfs(ow_audio_ctx *ctx, const ow_vfs *vfs)
{
    uint32_t i;
    if (!ctx) {
        return;
    }
    for (i = 0; i < OW_AUDIO_MAX_BANKS; ++i) {
        ow_audio_unload_gry_bank(ctx, i);
    }
    for (i = 0; i < (uint32_t)OW_AUDIO_FILES; ++i) {
        ow_audio_file_stop(ctx, (ow_audio_file)i);
    }
    ow_audio_flush_channels(ctx, -1);
    ow_audio_voice_stop(ctx);
    SDL_LockMutex(ctx->lock);
    ow_ogg_music_set_vfs(ctx->music, vfs);
    if (ctx->limit_mix) ow_peak_limiter_init(&ctx->limiter);
    ctx->vfs = vfs;
    SDL_UnlockMutex(ctx->lock);
}

void ow_audio_set_device_paused(ow_audio_ctx *ctx, int paused)
{
    if (!ctx || !ctx->device_stream) {
        return;
    }
    if (paused) {
        (void)SDL_PauseAudioStreamDevice(ctx->device_stream);
    } else {
        (void)SDL_ResumeAudioStreamDevice(ctx->device_stream);
    }
}

int ow_audio_device_is_open(const ow_audio_ctx *ctx)
{
    return (ctx && ctx->device_stream != NULL) ? 1 : 0;
}

void ow_audio_set_loud(ow_audio_ctx *ctx, float loud)
{
    if (!ctx) {
        return;
    }
    SDL_LockMutex(ctx->lock);
    ctx->loud = loud < 0.0f ? 0.0f : loud > 1.0f ? 1.0f : loud;
    if (ctx->limit_mix && ctx->loud == 0.0f) ow_peak_limiter_init(&ctx->limiter);
    SDL_UnlockMutex(ctx->lock);
}

static int install_loaded_bank(ow_audio_ctx *ctx, uint32_t bank_slot, ow_gry_bank *parsed)
{
    ow_sound_buffer *bufs = NULL;
    uint32_t i;

    if (parsed->num_waves > 0u) {
        bufs = (ow_sound_buffer *)calloc(parsed->num_waves, sizeof(ow_sound_buffer));
        if (!bufs) {
            return -1;
        }
        for (i = 0; i < parsed->num_waves; ++i) {
            char origin[192];
            snprintf(origin, sizeof(origin), "%s#wave%u",
                     parsed->source_name[0] ? parsed->source_name : "bank.gry",
                     (unsigned)i);
            /* 3D spatialized SFX are resolved to mono float32 @ mix_rate */
            if (ow_sound_pack_resolve(ctx->pack, &parsed->waves[i].pcm,
                                      origin, 1u, &bufs[i]) != 0) {
                uint32_t k;
                for (k = 0; k < i; ++k) {
                    ow_sound_buffer_free(&bufs[k]);
                }
                free(bufs);
                return -1;
            }
        }
    }

    SDL_LockMutex(ctx->lock);
    unload_bank_locked(ctx, bank_slot);
    ctx->banks[bank_slot].loaded     = 1;
    ctx->banks[bank_slot].bank       = *parsed;
    ctx->banks[bank_slot].wave_bufs  = bufs;
    ctx->banks[bank_slot].wave_count = parsed->num_waves;
    SDL_UnlockMutex(ctx->lock);
    return 0;
}

int ow_audio_load_gry_bank(ow_audio_ctx *ctx, uint32_t bank_slot, const char *rel_or_os_path)
{
    ow_gry_bank parsed;
    int rc = -1;

    if (!ctx || bank_slot >= OW_AUDIO_MAX_BANKS || !rel_or_os_path || !*rel_or_os_path) {
        return -1;
    }
    if (ctx->vfs) {
        rc = ow_gry_bank_load_vfs(ctx->vfs, rel_or_os_path, &parsed);
    }
    if (rc != 0) {
        rc = ow_gry_bank_load_file(rel_or_os_path, &parsed);
    }
    if (rc != 0) {
        return -1;
    }
    if (install_loaded_bank(ctx, bank_slot, &parsed) != 0) {
        ow_gry_bank_free(&parsed);
        return -1;
    }
    return 0;
}

int ow_audio_load_gry_bank_memory(ow_audio_ctx *ctx, uint32_t bank_slot,
                                  const uint8_t *data, size_t size, const char *name)
{
    ow_gry_bank parsed;
    if (!ctx || bank_slot >= OW_AUDIO_MAX_BANKS || !data || size == 0u) {
        return -1;
    }
    if (ow_gry_bank_load_memory(data, size, name, &parsed) != 0) {
        return -1;
    }
    if (install_loaded_bank(ctx, bank_slot, &parsed) != 0) {
        ow_gry_bank_free(&parsed);
        return -1;
    }
    return 0;
}

void ow_audio_unload_gry_bank(ow_audio_ctx *ctx, uint32_t bank_slot)
{
    if (!ctx || bank_slot >= OW_AUDIO_MAX_BANKS) {
        return;
    }
    SDL_LockMutex(ctx->lock);
    unload_bank_locked(ctx, bank_slot);
    SDL_UnlockMutex(ctx->lock);
}

const ow_gry_bank *ow_audio_get_gry_bank(const ow_audio_ctx *ctx, uint32_t bank_slot)
{
    if (!ctx || bank_slot >= OW_AUDIO_MAX_BANKS || !ctx->banks[bank_slot].loaded) {
        return NULL;
    }
    return &ctx->banks[bank_slot].bank;
}

const ow_sound_buffer *ow_audio_get_gry_wave_buffer(const ow_audio_ctx *ctx,
                                                    uint32_t bank_slot,
                                                    uint32_t wave_idx)
{
    if (!ctx || bank_slot >= OW_AUDIO_MAX_BANKS || !ctx->banks[bank_slot].loaded) {
        return NULL;
    }
    if (wave_idx >= ctx->banks[bank_slot].wave_count) {
        return NULL;
    }
    return &ctx->banks[bank_slot].wave_bufs[wave_idx];
}

/* How much of a sound takes which way, from where he is now. The library is there after 728
 * of its frames, but a sound begins as it is. */
static void aim_channel_locked(ow_audio_ctx *ctx, uint32_t ch, int at_once)
{
    ow_channel_voice *cv = &ctx->ch_voices[ch];
    ow_qmix_polar polar;
    float loud;
    uint32_t k;
    ow_qmix_compute_polar(&ctx->pool.listener, cv->place, &polar);
    loud = cv->loud * ow_qmix_fades(polar.distance, ctx->ch_maps[ch].near_by, ctx->ch_maps[ch].fades);
    for (k = 0; k < OW_QMIX_WAYS; ++k) {
        cv->then[k] = loud * polar.ways[k];
    }
    cv->until = at_once ? 0u : 728u * (ctx->mix_rate / OW_SIDE_FILTER_RATE);
    if (at_once) {
        memcpy(cv->now, cv->then, sizeof(cv->now));
    }
}

/* The library hears of his place and of where he looks when a sound begins or goes on, once in a
 * frame. Then all that he hears turns with him. */
static void ensure_listener_synced_locked(ow_audio_ctx *ctx)
{
    uint32_t i;
    if (ctx->pool.listener.synced || !ctx->has_pending_listener) {
        return;
    }
    ow_qmix_sync_listener(&ctx->pool.listener, &ctx->pending_listener);
    for (i = 0; i < OW_QMIX_MAX_3D_CHANNELS; ++i) {
        if (ctx->ch_voices[i].playing) {
            aim_channel_locked(ctx, i, 0);
        }
    }
}

/* What the program tells the library of a sound on a channel, as it begins or goes on */
static void tell_channel_locked(ow_audio_ctx *ctx, uint32_t ch, const float place[3], const ow_qmix_volume_result *vres, int at_once)
{
    ow_channel_voice *cv = &ctx->ch_voices[ch];
    memcpy(cv->place, place, sizeof(cv->place));
    cv->loud = vres->culled || vres->volume_i32 < 0 ? 0.0f : (float)vres->volume_i32 / 32767.0f;
    if (vres->use_distance_mapping) {
        ctx->ch_maps[ch].near_by = vres->dm_min_dist;
        ctx->ch_maps[ch].fades   = vres->dm_scale;
    }
    aim_channel_locked(ctx, ch, at_once);
}

void ow_audio_refresh_listener(ow_audio_ctx *ctx, const ow_p3_listener *listener)
{
    uint8_t done_mask[OW_QMIX_MAX_3D_CHANNELS];
    uint32_t i;

    if (!ctx) {
        return;
    }
    SDL_LockMutex(ctx->lock);
    if (listener) {
        ctx->pending_listener     = *listener;
        ctx->has_pending_listener = 1;
    }
    for (i = 0; i < OW_QMIX_MAX_3D_CHANNELS; ++i) {
        done_mask[i] = (!ctx->ch_voices[i].playing || ctx->ch_voices[i].finished) ? 1u : 0u;
        if (done_mask[i]) {
            memset(&ctx->ch_voices[i], 0, sizeof(ctx->ch_voices[i]));
        }
    }
    ow_qmix_pool_refresh(&ctx->pool, done_mask);
    SDL_UnlockMutex(ctx->lock);
}

static const ow_gry_sfx *find_sfx_in_banks_locked(const ow_audio_ctx *ctx,
                                                  int32_t bank_sfx_id,
                                                  uint32_t *out_bank_slot)
{
    uint32_t b;
    for (b = 0; b < OW_AUDIO_MAX_BANKS; ++b) {
        if (!ctx->banks[b].loaded) {
            continue;
        }
        {
            const ow_gry_sfx *sfx = ow_gry_bank_find_sfx(&ctx->banks[b].bank, bank_sfx_id);
            if (sfx) {
                if (out_bank_slot) {
                    *out_bank_slot = b;
                }
                return sfx;
            }
        }
    }
    return NULL;
}

int32_t ow_audio_start_packet(ow_audio_ctx *ctx, const ow_p3_sound_packet *pkt)
{
    uint32_t bank_slot = 0u;
    const ow_gry_sfx *sfx;
    float src_pos[3];
    ow_qmix_polar polar;
    uint32_t sub_idx;

    if (!ctx || !pkt) {
        return 0;
    }

    SDL_LockMutex(ctx->lock);
    sfx = find_sfx_in_banks_locked(ctx, pkt->bank_sfx_id, &bank_slot);
    if (!sfx || sfx->num_subs == 0u || ctx->pool.available < (int32_t)sfx->num_subs) {
        SDL_UnlockMutex(ctx->lock);
        return 0;
    }

    ensure_listener_synced_locked(ctx);
    ow_qmix_source_position(&ctx->pool.listener, pkt, src_pos);
    ow_qmix_compute_polar(&ctx->pool.listener, src_pos, &polar);

    for (sub_idx = 0; sub_idx < (uint32_t)sfx->num_subs; ++sub_idx) {
        const ow_gry_sub_layer *sub = &sfx->subs[sub_idx];
        ow_qmix_volume_result vres;
        int32_t ch;
        ow_channel_voice *cv;

        if (sub->wave_idx < 0 ||
            (uint32_t)sub->wave_idx >= ctx->banks[bank_slot].wave_count) {
            continue;
        }
        if (!ow_qmix_compute_volume(ctx->pool.listener.master_vol,
                                    sfx->base_vol, sub->entry_scale,
                                    pkt, polar.distance, &vres)) {
            /* Culled by max_dist + flags&0x20 */
            SDL_UnlockMutex(ctx->lock);
            return 0;
        }

        ch = ow_qmix_pool_alloc(&ctx->pool, pkt->bank_sfx_id, pkt->key,
                                pkt->logical_ch, (int32_t)sub_idx);
        if (ch < 0) {
            SDL_UnlockMutex(ctx->lock);
            return 0;
        }

        cv = &ctx->ch_voices[ch];
        memset(cv, 0, sizeof(*cv));
        cv->playing     = 1;
        cv->finished    = 0;
        cv->loop        = (sub->loop_flag == 1) ? 1 : 0;
        cv->bank_slot   = bank_slot;
        cv->wave_idx    = (uint32_t)sub->wave_idx;
        cv->base_vol    = sfx->base_vol;
        cv->entry_scale = sub->entry_scale;
        cv->cursor      = 0u;
        tell_channel_locked(ctx, (uint32_t)ch, src_pos, &vres, 1);
    }

    SDL_UnlockMutex(ctx->lock);
    return 1;
}

void ow_audio_update_packet(ow_audio_ctx *ctx, const ow_p3_sound_packet *pkt)
{
    float src_pos[3];
    ow_qmix_polar polar;
    uint32_t i;

    if (!ctx || !pkt) {
        return;
    }

    SDL_LockMutex(ctx->lock);
    ensure_listener_synced_locked(ctx);
    ow_qmix_source_position(&ctx->pool.listener, pkt, src_pos);
    ow_qmix_compute_polar(&ctx->pool.listener, src_pos, &polar);

    for (i = 0; i < OW_QMIX_MAX_3D_CHANNELS; ++i) {
        ow_qmix_phys_record *rec = &ctx->pool.records[i];
        ow_channel_voice *cv = &ctx->ch_voices[i];
        ow_qmix_volume_result vres;

        if (rec->id != pkt->bank_sfx_id) {
            continue;
        }
        if (pkt->key != -1 && rec->key != pkt->key) {
            continue;
        }
        if (!cv->playing) {
            continue;
        }
        (void)ow_qmix_compute_volume(ctx->pool.listener.master_vol,
                                     cv->base_vol, cv->entry_scale,
                                     pkt, polar.distance, &vres);
        tell_channel_locked(ctx, i, src_pos, &vres, 0);
    }
    SDL_UnlockMutex(ctx->lock);
}

void ow_audio_stop_packet(ow_audio_ctx *ctx, const ow_p3_sound_packet *pkt)
{
    int32_t stopped[OW_QMIX_MAX_3D_CHANNELS];
    int32_t n, i;

    if (!ctx || !pkt) {
        return;
    }
    SDL_LockMutex(ctx->lock);
    n = ow_qmix_pool_stop(&ctx->pool, pkt->bank_sfx_id, pkt->key, stopped);
    for (i = 0; i < n; ++i) {
        memset(&ctx->ch_voices[stopped[i]], 0, sizeof(ctx->ch_voices[stopped[i]]));
    }
    SDL_UnlockMutex(ctx->lock);
}

void ow_audio_flush_channels(ow_audio_ctx *ctx, int32_t channel)
{
    if (!ctx) {
        return;
    }
    SDL_LockMutex(ctx->lock);
    if (channel < 0) {
        ow_qmix_pool_flush_all(&ctx->pool);
        memset(ctx->ch_voices, 0, sizeof(ctx->ch_voices));
    } else if ((uint32_t)channel < OW_QMIX_MAX_3D_CHANNELS) {
        if (ctx->pool.records[channel].id != -1) {
            ctx->pool.records[channel].id      = -1;
            ctx->pool.records[channel].key     = -1;
            ctx->pool.records[channel].logical = -1;
            ctx->pool.records[channel].sub     = -1;
            ctx->pool.available++;
        }
        memset(&ctx->ch_voices[channel], 0, sizeof(ctx->ch_voices[channel]));
    }
    SDL_UnlockMutex(ctx->lock);
}

int32_t ow_audio_available_channels(const ow_audio_ctx *ctx)
{
    int32_t avail;
    if (!ctx) {
        return 0;
    }
    SDL_LockMutex(ctx->lock);
    avail = ctx->pool.available;
    SDL_UnlockMutex(ctx->lock);
    return avail;
}

int ow_audio_channel_is_active(const ow_audio_ctx *ctx, int32_t logical_ch)
{
    int active;
    if (!ctx || logical_ch < 0 || (uint32_t)logical_ch >= OW_QMIX_MAX_3D_CHANNELS) {
        return 0;
    }
    SDL_LockMutex(ctx->lock);
    active = ctx->pool.active[logical_ch] != 0u;
    SDL_UnlockMutex(ctx->lock);
    return active;
}

int32_t ow_audio_voice_load_pcm16(ow_audio_ctx *ctx, const ow_pcm16 *pcm,
                                  const char *origin_label, int32_t slot_id)
{
    ow_sound_buffer resolved;
    int32_t idx;

    if (!ctx || !pcm) {
        return -1;
    }
    if (ow_sound_pack_resolve(ctx->pack, pcm, origin_label, 2u, &resolved) != 0) {
        return -1;
    }

    SDL_LockMutex(ctx->lock);
    idx = ow_qmix_voice_alloc(&ctx->pool, slot_id);
    if (idx < 0) {
        SDL_UnlockMutex(ctx->lock);
        ow_sound_buffer_free(&resolved);
        return -1;
    }
    ow_sound_buffer_free(&ctx->voices_2d[idx].buf);
    ctx->voices_2d[idx].loaded  = 1;
    ctx->voices_2d[idx].slot_id = slot_id;
    ctx->voices_2d[idx].playing = 0;
    ctx->voices_2d[idx].cursor  = 0u;
    ctx->voices_2d[idx].level   = pcm->channels == 1u ? 0.7f : 1.0f;
    ctx->voices_2d[idx].volume  = ctx->voices_2d[idx].level;
    ctx->voices_2d[idx].buf     = resolved;
    SDL_UnlockMutex(ctx->lock);
    return idx;
}

int32_t ow_audio_voice_load(ow_audio_ctx *ctx, const char *rel_or_os_path, int32_t slot_id)
{
    ow_pcm16 pcm;
    int rc = -1;
    int32_t slot_idx;

    if (!ctx || !rel_or_os_path || !*rel_or_os_path) {
        return -1;
    }
    if (ctx->vfs) {
        uint8_t *raw = NULL;
        size_t sz = 0u;
        if (ow_vfs_read_all(ctx->vfs, rel_or_os_path, &raw, &sz) == OW_VFS_OK) {
            rc = ow_wav_decode_memory_pcm16(raw, sz, &pcm);
            ow_vfs_free(raw);
        }
    }
    if (rc != 0) {
        rc = ow_wav_decode_file_pcm16(rel_or_os_path, &pcm);
    }
    if (rc != 0) {
        return -1;
    }

    slot_idx = ow_audio_voice_load_pcm16(ctx, &pcm, rel_or_os_path, slot_id);
    ow_pcm16_free(&pcm);
    return slot_idx;
}

int32_t ow_audio_voice_play(ow_audio_ctx *ctx, int32_t slot_id)
{
    int32_t idx;
    if (!ctx) {
        return -1;
    }
    SDL_LockMutex(ctx->lock);
    idx = ow_qmix_voice_find(&ctx->pool, slot_id);
    if (idx < 0 || !ctx->voices_2d[idx].loaded) {
        SDL_UnlockMutex(ctx->lock);
        return -1;
    }
    ensure_listener_synced_locked(ctx);
    ctx->voices_2d[idx].cursor  = 0u;
    ctx->voices_2d[idx].volume  = ctx->voices_2d[idx].level *
                                  (float)(ctx->pool.listener.master_vol / 2) / 32767.0f; /* 0x4D3394 */
    ctx->voices_2d[idx].playing = 1;
    ctx->pool.voices[idx].playing = 1;
    ctx->active_voice_idx = idx;
    SDL_UnlockMutex(ctx->lock);
    return 0;
}

void ow_audio_voice_stop(ow_audio_ctx *ctx)
{
    uint32_t i;
    if (!ctx) {
        return;
    }
    SDL_LockMutex(ctx->lock);
    for (i = 0; i < OW_QMIX_MAX_2D_SLOTS; ++i) {
        ctx->voices_2d[i].playing   = 0;
        ctx->voices_2d[i].cursor    = 0u;
        ctx->pool.voices[i].playing = 0;
    }
    ctx->active_voice_idx = -1;
    SDL_UnlockMutex(ctx->lock);
}

void ow_audio_voice_free(ow_audio_ctx *ctx, int32_t slot_index)
{
    if (!ctx || slot_index < 0 || (uint32_t)slot_index >= OW_QMIX_MAX_2D_SLOTS) {
        return;
    }
    SDL_LockMutex(ctx->lock);
    ow_sound_buffer_free(&ctx->voices_2d[slot_index].buf);
    memset(&ctx->voices_2d[slot_index], 0, sizeof(ctx->voices_2d[slot_index]));
    ow_qmix_voice_free(&ctx->pool, slot_index);
    if (ctx->active_voice_idx == slot_index) {
        ctx->active_voice_idx = -1;
    }
    SDL_UnlockMutex(ctx->lock);
}

int32_t ow_audio_voice_is_done(const ow_audio_ctx *ctx)
{
    uint32_t i;
    int32_t done = 1;
    if (!ctx) {
        return 1;
    }
    SDL_LockMutex(ctx->lock);
    for (i = 0; i < OW_QMIX_MAX_2D_SLOTS; ++i) {
        if (ctx->voices_2d[i].loaded && ctx->voices_2d[i].playing) {
            done = 0;
            break;
        }
    }
    SDL_UnlockMutex(ctx->lock);
    return done;
}

const ow_sound_buffer *ow_audio_get_voice_buffer(const ow_audio_ctx *ctx, int32_t slot_id)
{
    int32_t idx;
    if (!ctx) {
        return NULL;
    }
    idx = ow_qmix_voice_find(&ctx->pool, slot_id);
    if (idx < 0 || !ctx->voices_2d[idx].loaded) {
        return NULL;
    }
    return &ctx->voices_2d[idx].buf;
}

int32_t ow_audio_cd_command(ow_audio_ctx *ctx, uint32_t cmd, int32_t track_or_arg)
{
    int32_t rc;
    if (!ctx || !ctx->music) {
        return -1;
    }
    SDL_LockMutex(ctx->lock);
    rc = ow_ogg_music_command(ctx->music, cmd, track_or_arg);
    SDL_UnlockMutex(ctx->lock);
    return rc;
}

int ow_audio_disc_play(ow_audio_ctx *ctx, int32_t track, uint32_t from, uint32_t frames)
{
    int rc;
    if (!ctx || !ctx->music) {
        return -1;
    }
    SDL_LockMutex(ctx->lock);
    rc = ow_ogg_music_play_from(ctx->music, track, from, frames);
    SDL_UnlockMutex(ctx->lock);
    return rc;
}

void ow_audio_disc_loud(ow_audio_ctx *ctx, float loud)
{
    if (!ctx || !ctx->music) {
        return;
    }
    SDL_LockMutex(ctx->lock);
    ow_ogg_music_set_volume(ctx->music, loud);
    SDL_UnlockMutex(ctx->lock);
}

static void swap_file_stream(ow_audio_ctx *ctx, ow_audio_file which, ow_wav_stream *stream)
{
    ow_file_voice *fv = &ctx->files[which];
    ow_wav_stream *before;
    SDL_LockMutex(ctx->lock);
    before     = fv->stream;
    fv->stream = stream;
    fv->level  = ow_wav_stream_sides(stream) == 1 ? 0.7f : 1.0f;
    SDL_UnlockMutex(ctx->lock);
    ow_wav_stream_close(before);
}

int ow_audio_file_play(ow_audio_ctx *ctx, ow_audio_file which, const char *rel_path, int loops)
{
    ow_wav_stream *stream = NULL;
    uint8_t *read = NULL, *bytes = NULL;
    size_t size = 0u;
    if (!ctx || (uint32_t)which >= (uint32_t)OW_AUDIO_FILES) {
        return -1;
    }
    if (rel_path && ctx->vfs && ow_vfs_read_all(ctx->vfs, rel_path, &read, &size) == OW_VFS_OK) {
        ow_pack_stream rep;
        if (ow_sound_pack_stream_wav(ctx->pack, read, size, rel_path, &rep)) {
            /* open takes ownership even when the device cannot convert this rate. */
            (void)ow_wav_stream_open(&stream, rep.bytes, rep.size, ctx->mix_rate, loops);
        }
        if (!stream) {
            bytes = (uint8_t *)malloc(size > 0u ? size : 1u);
            if (bytes && size > 0u) memcpy(bytes, read, size);
        }
        ow_vfs_free(read);
    }
    if (bytes) {
        (void)ow_wav_stream_open(&stream, bytes, size, ctx->mix_rate, loops);
    }
    swap_file_stream(ctx, which, stream);
    return stream ? 0 : -1;
}

void ow_audio_file_stop(ow_audio_ctx *ctx, ow_audio_file which)
{
    if (ctx && (uint32_t)which < (uint32_t)OW_AUDIO_FILES) {
        swap_file_stream(ctx, which, NULL);
    }
}

void ow_audio_file_loud(ow_audio_ctx *ctx, ow_audio_file which, float loud)
{
    if (ctx && (uint32_t)which < (uint32_t)OW_AUDIO_FILES) {
        SDL_LockMutex(ctx->lock);
        ctx->files[which].loud = loud < 0.0f ? 0.0f : loud > 1.0f ? 1.0f : loud;
        SDL_UnlockMutex(ctx->lock);
    }
}

int ow_audio_file_is_playing(const ow_audio_ctx *ctx, ow_audio_file which)
{
    int plays;
    if (!ctx || (uint32_t)which >= (uint32_t)OW_AUDIO_FILES) {
        return 0;
    }
    SDL_LockMutex(ctx->lock);
    plays = ctx->files[which].stream != NULL;
    SDL_UnlockMutex(ctx->lock);
    return plays;
}

ow_ogg_music *ow_audio_music(ow_audio_ctx *ctx)
{
    return ctx ? ctx->music : NULL;
}

void ow_audio_get_pack_stats(const ow_audio_ctx *ctx, ow_sound_pack_stats *out_stats)
{
    if (!ctx) {
        if (out_stats) {
            memset(out_stats, 0, sizeof(*out_stats));
        }
        return;
    }
    ow_sound_pack_get_stats(ctx->pack, out_stats);
}

void ow_audio_mix_frames(ow_audio_ctx *ctx, float *out_stereo_f32, uint32_t num_frames)
{
    if (!ctx || !out_stereo_f32 || num_frames == 0u) {
        return;
    }
    SDL_LockMutex(ctx->lock);
    mix_frames_locked(ctx, out_stereo_f32, num_frames);
    SDL_UnlockMutex(ctx->lock);
}

/* ---------------------------------------------------------------------------
 * Phase 3 ABI singleton adapter (ow_p3_audio_api)
 * --------------------------------------------------------------------------- */

static ow_audio_ctx       *g_p3_audio = NULL;
static ow_audio_config     g_p3_audio_cfg;
static int                 g_p3_audio_cfg_set = 0;
static ow_sound_pack_stats g_p3_audio_last_stats;

void ow_sdl3_audio_configure_singleton(const ow_audio_config *cfg)
{
    if (cfg) {
        g_p3_audio_cfg = *cfg;
        g_p3_audio_cfg_set = 1;
    } else {
        ow_audio_config_defaults(&g_p3_audio_cfg);
        g_p3_audio_cfg_set = 1;
    }
}

void ow_sdl3_audio_get_singleton_stats(ow_sound_pack_stats *out_stats)
{
    if (!out_stats) {
        return;
    }
    if (g_p3_audio) {
        ow_audio_get_pack_stats(g_p3_audio, out_stats);
        g_p3_audio_last_stats = *out_stats;
    } else {
        *out_stats = g_p3_audio_last_stats;
    }
}

static int32_t OW_P3_CALL p3_audio_init(void)
{
    if (g_p3_audio) {
        return 0;
    }
    memset(&g_p3_audio_last_stats, 0, sizeof(g_p3_audio_last_stats));
    if (!g_p3_audio_cfg_set) {
        ow_audio_config_defaults(&g_p3_audio_cfg);
        g_p3_audio_cfg_set = 1;
    }
    if (ow_audio_create(&g_p3_audio, &g_p3_audio_cfg) == 0) {
        return 0;
    }
    if (g_p3_audio_cfg.open_device) {
        ow_audio_config offline = g_p3_audio_cfg;
        offline.open_device = 0;
        if (ow_audio_create(&g_p3_audio, &offline) == 0) {
            return 0;
        }
    }
    return -1;
}

static void OW_P3_CALL p3_audio_shutdown(void)
{
    if (g_p3_audio) {
        ow_audio_get_pack_stats(g_p3_audio, &g_p3_audio_last_stats);
        ow_audio_destroy(g_p3_audio);
        g_p3_audio = NULL;
    }
}

static int32_t OW_P3_CALL p3_audio_load_bank(uint32_t bank_slot, const char *rel_path)
{
    return g_p3_audio ? (int32_t)ow_audio_load_gry_bank(g_p3_audio, bank_slot, rel_path) : -1;
}

static void OW_P3_CALL p3_audio_unload_bank(uint32_t bank_slot)
{
    if (g_p3_audio) {
        ow_audio_unload_gry_bank(g_p3_audio, bank_slot);
    }
}

static void OW_P3_CALL p3_audio_refresh_listener(const ow_p3_listener *listener)
{
    if (g_p3_audio) {
        ow_audio_refresh_listener(g_p3_audio, listener);
    }
}

static int32_t OW_P3_CALL p3_audio_start_packet(const ow_p3_sound_packet *pkt)
{
    return g_p3_audio ? ow_audio_start_packet(g_p3_audio, pkt) : 0;
}

static void OW_P3_CALL p3_audio_update_packet(const ow_p3_sound_packet *pkt)
{
    if (g_p3_audio) {
        ow_audio_update_packet(g_p3_audio, pkt);
    }
}

static void OW_P3_CALL p3_audio_stop_packet(const ow_p3_sound_packet *pkt)
{
    if (g_p3_audio) {
        ow_audio_stop_packet(g_p3_audio, pkt);
    }
}

static void OW_P3_CALL p3_audio_flush_channels(int32_t channel)
{
    if (g_p3_audio) {
        ow_audio_flush_channels(g_p3_audio, channel);
    }
}

static int32_t OW_P3_CALL p3_audio_voice_load(const char *rel_path, int32_t slot_id)
{
    return g_p3_audio ? ow_audio_voice_load(g_p3_audio, rel_path, slot_id) : -1;
}

static int32_t OW_P3_CALL p3_audio_voice_play(int32_t slot_id)
{
    return g_p3_audio ? ow_audio_voice_play(g_p3_audio, slot_id) : -1;
}

static void OW_P3_CALL p3_audio_voice_stop(void)
{
    if (g_p3_audio) {
        ow_audio_voice_stop(g_p3_audio);
    }
}

static void OW_P3_CALL p3_audio_voice_free(int32_t slot_index)
{
    if (g_p3_audio) {
        ow_audio_voice_free(g_p3_audio, slot_index);
    }
}

static int32_t OW_P3_CALL p3_audio_voice_is_done(void)
{
    return g_p3_audio ? ow_audio_voice_is_done(g_p3_audio) : 1;
}

static int32_t OW_P3_CALL p3_audio_cd_command(uint32_t cmd, int32_t track_or_arg)
{
    return g_p3_audio ? ow_audio_cd_command(g_p3_audio, cmd, track_or_arg) : -1;
}

void ow_sdl3_audio_fill_api(ow_p3_audio_api *out_api)
{
    if (!out_api) {
        return;
    }
    out_api->init             = p3_audio_init;
    out_api->shutdown         = p3_audio_shutdown;
    out_api->load_gry_bank    = p3_audio_load_bank;
    out_api->unload_gry_bank  = p3_audio_unload_bank;
    out_api->refresh_listener = p3_audio_refresh_listener;
    out_api->start_packet     = p3_audio_start_packet;
    out_api->update_packet    = p3_audio_update_packet;
    out_api->stop_packet      = p3_audio_stop_packet;
    out_api->flush_channels   = p3_audio_flush_channels;
    out_api->voice_load       = p3_audio_voice_load;
    out_api->voice_play       = p3_audio_voice_play;
    out_api->voice_stop       = p3_audio_voice_stop;
    out_api->voice_free       = p3_audio_voice_free;
    out_api->voice_is_done    = p3_audio_voice_is_done;
    out_api->cd_command       = p3_audio_cd_command;
}
