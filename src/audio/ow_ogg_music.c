#include "audio/ow_ogg_music.h"
#include "audio/ow_sound_pack.h"

#include <SDL3/SDL_audio.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(OW_HAVE_VORBISFILE)
#  include <vorbis/vorbisfile.h>
#elif defined(OW_HAVE_STB_VORBIS)
#  define STB_VORBIS_HEADER_ONLY
#  include "stb_vorbis.c"
#endif

typedef struct ow_mem_cursor {
    uint8_t *data;
    size_t   size;
    size_t   pos;
} ow_mem_cursor;

struct ow_ogg_music {
    const ow_vfs    *vfs;
    char             music_dir[512];
    uint32_t         target_sample_rate;
    int              is_open;
    ow_cd_status     status;
    int32_t          current_track;
    int              loop;
    float            volume;
    int              muted;
    int32_t          available_tracks;
    uint32_t         src_rate;
    uint16_t         src_channels;
    int              ends;       /* it does not play to the track's end, */
    uint64_t         left;       /* but for so many more of its frames */

    ow_sound_pack   *pack;
    const uint8_t   *pcm;   /* when non-NULL: view in mem.data, size/pos refer to PCM bytes */
    ow_mem_cursor    mem;
    int              decoder_open;
#if defined(OW_HAVE_VORBISFILE)
    OggVorbis_File   vf;
#elif defined(OW_HAVE_STB_VORBIS)
    stb_vorbis      *stb;
#endif
    SDL_AudioStream *resample_stream;
};

#if defined(OW_HAVE_VORBISFILE)
static size_t mem_ov_read(void *ptr, size_t size, size_t nmemb, void *datasource)
{
    ow_mem_cursor *c = (ow_mem_cursor *)datasource;
    size_t want = size * nmemb;
    size_t avail;
    size_t items;

    if (!c || size == 0u || nmemb == 0u || c->pos >= c->size) {
        return 0u;
    }
    avail = c->size - c->pos;
    if (want > avail) {
        want = avail;
    }
    items = want / size;
    if (items > 0u) {
        memcpy(ptr, c->data + c->pos, items * size);
        c->pos += items * size;
    }
    return items;
}

static int mem_ov_seek(void *datasource, ogg_int64_t offset, int whence)
{
    ow_mem_cursor *c = (ow_mem_cursor *)datasource;
    int64_t next;
    if (!c) {
        return -1;
    }
    if (whence == SEEK_SET) {
        next = (int64_t)offset;
    } else if (whence == SEEK_CUR) {
        next = (int64_t)c->pos + (int64_t)offset;
    } else if (whence == SEEK_END) {
        next = (int64_t)c->size + (int64_t)offset;
    } else {
        return -1;
    }
    if (next < 0 || (uint64_t)next > (uint64_t)c->size) {
        return -1;
    }
    c->pos = (size_t)next;
    return 0;
}

static long mem_ov_tell(void *datasource)
{
    ow_mem_cursor *c = (ow_mem_cursor *)datasource;
    return c ? (long)c->pos : -1L;
}
#endif /* OW_HAVE_VORBISFILE */

static void close_current_stream(ow_ogg_music *m)
{
    if (!m) {
        return;
    }
    if (m->resample_stream) {
        SDL_DestroyAudioStream(m->resample_stream);
        m->resample_stream = NULL;
    }
    if (m->decoder_open && !m->pcm) {
#if defined(OW_HAVE_VORBISFILE)
        ov_clear(&m->vf);
#elif defined(OW_HAVE_STB_VORBIS)
        if (m->stb) {
            stb_vorbis_close(m->stb);
            m->stb = NULL;
        }
#endif
    }
    m->decoder_open = 0;
    m->pcm = NULL;
    free(m->mem.data);
    m->mem.data = NULL;
    m->mem.size = 0u;
    m->mem.pos  = 0u;
    m->src_rate     = 0u;
    m->src_channels = 0u;
}

static int read_os_file(const char *path, uint8_t **out_data, size_t *out_size)
{
    FILE *fp;
    long sz;
    uint8_t *buf;

    fp = fopen(path, "rb");
    if (!fp) {
        return -1;
    }
    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return -1;
    }
    sz = ftell(fp);
    if (sz <= 0 || sz > 128L * 1024L * 1024L) {
        fclose(fp);
        return -1;
    }
    rewind(fp);
    buf = (uint8_t *)malloc((size_t)sz);
    if (!buf) {
        fclose(fp);
        return -1;
    }
    if (fread(buf, 1u, (size_t)sz, fp) != (size_t)sz) {
        free(buf);
        fclose(fp);
        return -1;
    }
    fclose(fp);
    *out_data = buf;
    *out_size = (size_t)sz;
    return 0;
}

static int track_exists(const ow_ogg_music *m, int32_t track_num)
{
    char rel[64];
    char os_path[640];

    if (track_num < OW_CD_FIRST_TRACK || track_num > OW_CD_LAST_TRACK) {
        return 0;
    }
    if (m->music_dir[0] != '\0') {
        FILE *fp;
        snprintf(os_path, sizeof(os_path), "%s/Track%02d.ogg", m->music_dir, (int)track_num);
        fp = fopen(os_path, "rb");
        if (fp) {
            fclose(fp);
            return 1;
        }
        snprintf(os_path, sizeof(os_path), "%s/track%02d.ogg", m->music_dir, (int)track_num);
        fp = fopen(os_path, "rb");
        if (fp) {
            fclose(fp);
            return 1;
        }
    }
    if (m->vfs) {
        snprintf(rel, sizeof(rel), "music/Track%02d.ogg", (int)track_num);
        if (ow_vfs_resolve(m->vfs, rel, os_path, sizeof(os_path), NULL) == 1) {
            return 1;
        }
    }
    return 0;
}

static int load_track_bytes(const ow_ogg_music *m, int32_t track_num,
                            uint8_t **out_data, size_t *out_size)
{
    char rel[64];
    char os_path[640];

    if (track_num < OW_CD_FIRST_TRACK || track_num > OW_CD_LAST_TRACK) {
        return -1;
    }
    if (m->music_dir[0] != '\0') {
        snprintf(os_path, sizeof(os_path), "%s/Track%02d.ogg", m->music_dir, (int)track_num);
        if (read_os_file(os_path, out_data, out_size) == 0) {
            return 0;
        }
        snprintf(os_path, sizeof(os_path), "%s/track%02d.ogg", m->music_dir, (int)track_num);
        if (read_os_file(os_path, out_data, out_size) == 0) {
            return 0;
        }
    }
    if (m->vfs) {
        uint8_t *vfs_buf = NULL;
        size_t vfs_sz = 0u;
        snprintf(rel, sizeof(rel), "music/Track%02d.ogg", (int)track_num);
        if (ow_vfs_read_all(m->vfs, rel, &vfs_buf, &vfs_sz) == OW_VFS_OK) {
            /* Copy into standard malloc buffer so close_current_stream uses free() uniformly */
            uint8_t *copy = (uint8_t *)malloc(vfs_sz > 0u ? vfs_sz : 1u);
            if (!copy) {
                ow_vfs_free(vfs_buf);
                return -1;
            }
            if (vfs_sz > 0u) {
                memcpy(copy, vfs_buf, vfs_sz);
            }
            ow_vfs_free(vfs_buf);
            *out_data = copy;
            *out_size = vfs_sz;
            return 0;
        }
    }
    return -1;
}

static int open_track_decoder(ow_ogg_music *m, int32_t track_num)
{
    uint8_t *data = NULL;
    size_t size = 0u;
    SDL_AudioSpec src_spec;
    SDL_AudioSpec dst_spec;

    close_current_stream(m);

    if (load_track_bytes(m, track_num, &data, &size) != 0) {
        return -1;
    }
    m->mem.data = data;
    m->mem.size = size;
    m->mem.pos  = 0u;

#if defined(OW_HAVE_VORBISFILE)
    {
        ov_callbacks cb;
        vorbis_info *vi;
        cb.read_func  = mem_ov_read;
        cb.seek_func  = mem_ov_seek;
        cb.close_func = NULL;
        cb.tell_func  = mem_ov_tell;

        if (ov_open_callbacks(&m->mem, &m->vf, NULL, 0, cb) != 0) {
            close_current_stream(m);
            return -1;
        }
        m->decoder_open = 1;
        vi = ov_info(&m->vf, -1);
        if (!vi || vi->rate <= 0 || (vi->channels != 1 && vi->channels != 2)) {
            close_current_stream(m);
            return -1;
        }
        m->src_rate     = (uint32_t)vi->rate;
        m->src_channels = (uint16_t)vi->channels;
    }
#elif defined(OW_HAVE_STB_VORBIS)
    {
        int err = 0;
        stb_vorbis_info info;
        m->stb = stb_vorbis_open_memory(m->mem.data, (int)m->mem.size, &err, NULL);
        if (!m->stb) {
            close_current_stream(m);
            return -1;
        }
        m->decoder_open = 1;
        info = stb_vorbis_get_info(m->stb);
        if (info.sample_rate == 0u || (info.channels != 1 && info.channels != 2)) {
            close_current_stream(m);
            return -1;
        }
        m->src_rate     = (uint32_t)info.sample_rate;
        m->src_channels = (uint16_t)info.channels;
    }
#else
    close_current_stream(m);
    return -1;
#endif

    /* Ask the native decoder for the duration before accepting an optional
     * replacement. Keep the open decoder on a miss, including a bad duration. */
    if (ow_sound_pack_enabled(m->pack)) {
        ow_pack_stream rep;
        uint64_t frames = 0u;
#if defined(OW_HAVE_VORBISFILE)
        ogg_int64_t total = ov_pcm_total(&m->vf, -1);
        if (total > 0) frames = (uint64_t)total;
#elif defined(OW_HAVE_STB_VORBIS)
        frames = stb_vorbis_stream_length_in_samples(m->stb);
#endif
        if (ow_sound_pack_stream_cd(m->pack, data, size, m->src_rate, m->src_channels, frames, &rep)) {
            close_current_stream(m);
            m->mem.data = rep.bytes;
            m->mem.size = (size_t)rep.frames * rep.channels * 2u;
            m->pcm = rep.pcm;
            m->src_rate = rep.rate;
            m->src_channels = rep.channels;
            m->decoder_open = 1;
        }
    }
    src_spec.format   = m->pcm ? SDL_AUDIO_S16LE : SDL_AUDIO_F32;
    src_spec.channels = (int)m->src_channels;
    src_spec.freq     = (int)m->src_rate;

    dst_spec.format   = SDL_AUDIO_F32;
    dst_spec.channels = 2;
    dst_spec.freq     = (int)m->target_sample_rate;

    m->resample_stream = SDL_CreateAudioStream(&src_spec, &dst_spec);
    if (!m->resample_stream) {
        close_current_stream(m);
        return -1;
    }

    m->current_track = track_num;
    return 0;
}

static void rewind_decoder(ow_ogg_music *m, int discard_pending)
{
    if (!m || !m->decoder_open) {
        return;
    }
    if (m->pcm) {
        m->mem.pos = 0u;
    } else {
#if defined(OW_HAVE_VORBISFILE)
        (void)ov_pcm_seek(&m->vf, 0);
#elif defined(OW_HAVE_STB_VORBIS)
        stb_vorbis_seek_start(m->stb);
#endif
    }
    if (discard_pending && m->resample_stream) {
        SDL_ClearAudioStream(m->resample_stream);
    }
}

int ow_ogg_music_create(ow_ogg_music **out_music,
                        const ow_vfs *vfs,
                        const char *music_dir,
                        uint32_t target_sample_rate)
{
    ow_ogg_music *m;

    if (!out_music) {
        return -1;
    }
    *out_music = NULL;

    m = (ow_ogg_music *)calloc(1u, sizeof(*m));
    if (!m) {
        return -1;
    }
    m->vfs                = vfs;
    m->target_sample_rate = (target_sample_rate > 0u) ? target_sample_rate : 48000u;
    m->status             = OW_CD_STATUS_CLOSED;
    m->current_track      = OW_CD_FIRST_TRACK;
    m->loop               = 1;
    m->volume             = 1.0f;
    if (music_dir && *music_dir) {
        snprintf(m->music_dir, sizeof(m->music_dir), "%s", music_dir);
    }

    *out_music = m;
    return 0;
}

void ow_ogg_music_destroy(ow_ogg_music *m)
{
    if (!m) {
        return;
    }
    close_current_stream(m);
    free(m);
}

void ow_ogg_music_set_vfs(ow_ogg_music *m, const ow_vfs *vfs)
{
    if (!m) {
        return;
    }
    close_current_stream(m);
    m->vfs     = vfs;
    m->is_open = 0;
    m->status  = OW_CD_STATUS_CLOSED;
}

void ow_ogg_music_set_sound_pack(ow_ogg_music *m, ow_sound_pack *pack)
{
    if (m && m->pack != pack) {
        ow_ogg_music_set_vfs(m, m->vfs);
        m->pack = pack;
    }
}

int ow_ogg_music_open(ow_ogg_music *m)
{
    int32_t t;
    int32_t count = 0;

    if (!m) {
        return -1;
    }
    for (t = OW_CD_FIRST_TRACK; t <= OW_CD_LAST_TRACK; ++t) {
        if (track_exists(m, t)) {
            count++;
        }
    }
    m->available_tracks = count;
    m->is_open          = 1;
    if (m->status == OW_CD_STATUS_CLOSED) {
        m->status = OW_CD_STATUS_STOPPED;
    }
    return 0;
}

int ow_ogg_music_play_track(ow_ogg_music *m, int32_t track_num, int loop)
{
    if (!m) {
        return -1;
    }
    if (!m->is_open) {
        (void)ow_ogg_music_open(m);
    }
    if (track_num < OW_CD_FIRST_TRACK || track_num > OW_CD_LAST_TRACK) {
        return -1;
    }
    if (!m->decoder_open || m->current_track != track_num) {
        if (open_track_decoder(m, track_num) != 0) {
            return -1;
        }
    } else {
        rewind_decoder(m, 1);
    }
    m->loop   = (loop != 0);
    m->ends   = 0;
    m->status = OW_CD_STATUS_PLAYING;
    return 0;
}

int ow_ogg_music_play_from(ow_ogg_music *m, int32_t track_num, uint32_t from, uint32_t frames)
{
    if (ow_ogg_music_play_track(m, track_num, 0) != 0) {
        return -1;
    }
    if (from > 0u) {
        const uint64_t at = (uint64_t)from * m->src_rate / 75u;
        if (m->pcm) {
            const size_t stride = (size_t)m->src_channels * 2u;
            m->mem.pos = at >= m->mem.size / stride ? m->mem.size : (size_t)at * stride;
        } else {
#if defined(OW_HAVE_VORBISFILE)
            (void)ov_pcm_seek(&m->vf, (ogg_int64_t)at);
#elif defined(OW_HAVE_STB_VORBIS)
            (void)stb_vorbis_seek(m->stb, at > UINT32_MAX ? UINT32_MAX : (unsigned int)at);
#endif
        }
    }
    m->ends = frames > 0u;
    m->left = (uint64_t)frames * m->src_rate / 75u;
    return 0;
}

void ow_ogg_music_pause(ow_ogg_music *m)
{
    if (m && m->status == OW_CD_STATUS_PLAYING) {
        m->status = OW_CD_STATUS_PAUSED;
    }
}

void ow_ogg_music_resume(ow_ogg_music *m)
{
    if (m && m->decoder_open && m->status == OW_CD_STATUS_PAUSED) {
        m->status = OW_CD_STATUS_PLAYING;
    }
}

void ow_ogg_music_stop(ow_ogg_music *m)
{
    if (!m || !m->is_open) {
        return;
    }
    rewind_decoder(m, 1);
    m->status = OW_CD_STATUS_STOPPED;
}

void ow_ogg_music_set_volume(ow_ogg_music *m, float volume_0_to_1)
{
    if (!m) {
        return;
    }
    if (volume_0_to_1 < 0.0f) volume_0_to_1 = 0.0f;
    if (volume_0_to_1 > 1.0f) volume_0_to_1 = 1.0f;
    m->volume = volume_0_to_1;
}

float ow_ogg_music_get_volume(const ow_ogg_music *m)
{
    return m ? m->volume : 0.0f;
}

ow_cd_status ow_ogg_music_get_status(const ow_ogg_music *m)
{
    return m ? m->status : OW_CD_STATUS_CLOSED;
}

int32_t ow_ogg_music_current_track(const ow_ogg_music *m)
{
    return m ? m->current_track : 0;
}

int32_t ow_ogg_music_available_track_count(const ow_ogg_music *m)
{
    return m ? m->available_tracks : 0;
}

uint32_t ow_ogg_music_source_sample_rate(const ow_ogg_music *m)
{
    return m ? m->src_rate : 0u;
}

uint16_t ow_ogg_music_source_channels(const ow_ogg_music *m)
{
    return m ? m->src_channels : 0u;
}

int32_t ow_ogg_music_command(ow_ogg_music *m, uint32_t cmd, int32_t arg)
{
    if (!m) {
        return -1;
    }
    switch ((ow_cd_cmd)cmd) {
    case OW_CD_CMD_OPEN:
        return (int32_t)ow_ogg_music_open(m);
    case OW_CD_CMD_PLAY_TRACK: {
        int32_t trk = (arg >= OW_CD_FIRST_TRACK && arg <= OW_CD_LAST_TRACK)
                      ? arg : m->current_track;
        return (int32_t)ow_ogg_music_play_track(m, trk, m->loop);
    }
    case OW_CD_CMD_PLAY_RANGE: {
        int32_t trk = (arg >= OW_CD_FIRST_TRACK && arg <= OW_CD_LAST_TRACK)
                      ? arg : m->current_track;
        return (int32_t)ow_ogg_music_play_track(m, trk, 1);
    }
    case OW_CD_CMD_RESUME:
        if (!m->is_open) return 0;
        ow_ogg_music_resume(m);
        return 0;
    case OW_CD_CMD_PAUSE:
        if (!m->is_open) return 0;
        ow_ogg_music_pause(m);
        return 0;
    case OW_CD_CMD_STOP:
        if (!m->is_open) return 0;
        ow_ogg_music_stop(m);
        return 0;
    case OW_CD_CMD_SEEK:
        if (!m->is_open) return 0;
        if (arg >= OW_CD_FIRST_TRACK && arg <= OW_CD_LAST_TRACK) {
            return (int32_t)open_track_decoder(m, arg);
        }
        rewind_decoder(m, 1);
        return 0;
    case OW_CD_CMD_UNMUTE:
        m->muted = 0;
        return 0;
    case OW_CD_CMD_CLOSE:
        close_current_stream(m);
        m->is_open = 0;
        m->status  = OW_CD_STATUS_CLOSED;
        return 0;
    case OW_CD_CMD_STATUS:
        return (int32_t)m->status;
    case OW_CD_CMD_SET_LOOP:
        m->loop = (arg != 0);
        return 0;
    case OW_CD_CMD_SET_VOLUME:
        ow_ogg_music_set_volume(m, (float)arg / 100.0f);
        return 0;
    default:
        return 0;
    }
}

static int feed_decoded_chunk(ow_ogg_music *m)
{
    float inter[1024 * 2];
    int frames_read = 0;

    if (!m || !m->decoder_open || !m->resample_stream || (m->ends && m->left == 0u)) {
        return 0;
    }

    if (m->pcm) {
        const size_t stride = (size_t)m->src_channels * 2u;
        size_t count = (m->mem.size - m->mem.pos) / stride;
        if (count > 1024u) count = 1024u;
        if (m->ends && count > m->left) count = (size_t)m->left;
        if (!count) return 0;
        if (!SDL_PutAudioStreamData(m->resample_stream, m->pcm + m->mem.pos, (int)(count * stride)))
            return -1;
        m->mem.pos += count * stride;
        if (m->ends) m->left -= count;
        return (int)count;
    }

#if defined(OW_HAVE_VORBISFILE)
    {
        float **pcm = NULL;
        int section = 0;
        long ret = ov_read_float(&m->vf, &pcm, 1024, &section);
        if (ret > 0 && pcm) {
            long i;
            frames_read = (int)ret;
            if (m->src_channels == 1u) {
                for (i = 0; i < ret; ++i) {
                    inter[i] = pcm[0][i];
                }
            } else {
                for (i = 0; i < ret; ++i) {
                    inter[i * 2 + 0] = pcm[0][i];
                    inter[i * 2 + 1] = pcm[1][i];
                }
            }
        } else if (ret == 0) {
            return 0; /* EOF */
        } else {
            return -1;
        }
    }
#elif defined(OW_HAVE_STB_VORBIS)
    {
        int n = stb_vorbis_get_samples_float_interleaved(
            m->stb, (int)m->src_channels, inter, 1024 * (int)m->src_channels);
        if (n <= 0) {
            return 0;
        }
        frames_read = n;
    }
#endif

    if (m->ends) {
        if ((uint64_t)frames_read > m->left) {
            frames_read = (int)m->left;
        }
        m->left -= (uint64_t)frames_read;
    }
    if (frames_read > 0) {
        int bytes = frames_read * (int)m->src_channels * (int)sizeof(float);
        if (!SDL_PutAudioStreamData(m->resample_stream, inter, bytes)) {
            return -1;
        }
    }
    return frames_read;
}

uint32_t ow_ogg_music_read_f32_stereo(ow_ogg_music *m,
                                      float *dst_interleaved,
                                      uint32_t max_frames)
{
    uint32_t written = 0u;
    float gain;
    uint32_t i;

    if (!m || !dst_interleaved || max_frames == 0u ||
        m->status != OW_CD_STATUS_PLAYING || !m->decoder_open || !m->resample_stream) {
        return 0u;
    }

    while (written < max_frames) {
        int want_bytes = (int)((max_frames - written) * 2u * sizeof(float));
        int avail = SDL_GetAudioStreamAvailable(m->resample_stream);

        if (avail < want_bytes) {
            int fed = feed_decoded_chunk(m);
            if (fed == 0) {
                if (m->loop) {
                    /* At a loop the queued tail still belongs to the sound. */
                    rewind_decoder(m, 0);
                    fed = feed_decoded_chunk(m);
                    if (fed <= 0) {
                        m->status = OW_CD_STATUS_STOPPED;
                        break;
                    }
                } else {
                    SDL_FlushAudioStream(m->resample_stream);
                    avail = SDL_GetAudioStreamAvailable(m->resample_stream);
                    if (avail <= 0) {
                        m->status = OW_CD_STATUS_STOPPED;
                        break;
                    }
                }
            } else if (fed < 0) {
                m->status = OW_CD_STATUS_STOPPED;
                break;
            }
        }

        avail = SDL_GetAudioStreamAvailable(m->resample_stream);
        if (avail < 0) {
            m->status = OW_CD_STATUS_STOPPED;
            break;
        }
        /* A short final piece can still be in the resampler's lookahead. */
        if (!avail) continue;
        {
            int to_get = (avail < want_bytes) ? avail : want_bytes;
            int got = SDL_GetAudioStreamData(m->resample_stream,
                                             dst_interleaved + (size_t)written * 2u,
                                             to_get);
            if (got <= 0) {
                break;
            }
            written += (uint32_t)((size_t)got / (2u * sizeof(float)));
        }
    }

    gain = m->muted ? 0.0f : m->volume;
    if (gain != 1.0f) {
        for (i = 0; i < written * 2u; ++i) {
            dst_interleaved[i] *= gain;
        }
    }
    return written;
}
