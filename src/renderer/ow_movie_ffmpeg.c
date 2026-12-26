#include "renderer/ow_movie.h"

#include <stdlib.h>
#include <string.h>

#if defined(OW_HAVE_FFMPEG) && OW_HAVE_FFMPEG

#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/imgutils.h>
#include <libswscale/swscale.h>

struct ow_movie {
    AVFormatContext    *fmt;
    AVCodecContext     *dec;
    struct SwsContext  *sws;
    AVPacket           *pkt;
    AVFrame            *frame;
    AVFrame            *previous;
    int                 hold;
    int                 video_stream;
    ow_movie_info       info;
};

int ow_movie_is_supported(void)
{
    return 1;
}

int ow_movie_open_path(const char *os_path, ow_movie **out_movie)
{
    ow_movie *m;
    const AVCodec *codec = NULL;
    AVStream *st;
    AVRational r;

    if (os_path == NULL || out_movie == NULL) {
        return -1;
    }
    *out_movie = NULL;

    m = (ow_movie *)calloc(1u, sizeof(ow_movie));
    if (m == NULL) {
        return -1;
    }
    m->video_stream = -1;

    if (avformat_open_input(&m->fmt, os_path, NULL, NULL) < 0) {
        ow_movie_close(m);
        return -1;
    }
    if (avformat_find_stream_info(m->fmt, NULL) < 0) {
        ow_movie_close(m);
        return -1;
    }

    m->video_stream = av_find_best_stream(m->fmt, AVMEDIA_TYPE_VIDEO, -1, -1, &codec, 0);
    if (m->video_stream < 0 || codec == NULL) {
        ow_movie_close(m);
        return -1;
    }

    st = m->fmt->streams[m->video_stream];
    m->dec = avcodec_alloc_context3(codec);
    if (m->dec == NULL) {
        ow_movie_close(m);
        return -1;
    }
    if (avcodec_parameters_to_context(m->dec, st->codecpar) < 0) {
        ow_movie_close(m);
        return -1;
    }
    if (avcodec_open2(m->dec, codec, NULL) < 0) {
        ow_movie_close(m);
        return -1;
    }

    m->pkt   = av_packet_alloc();
    m->frame = av_frame_alloc();
    m->previous = av_frame_alloc();
    if (!m->previous || m->pkt == NULL || m->frame == NULL || m->dec->width <= 0 || m->dec->height <= 0 ||
        av_image_check_size((unsigned)m->dec->width, (unsigned)m->dec->height, 0, NULL) < 0) {
        ow_movie_close(m);
        return -1;
    }

    m->info.width  = m->dec->width;
    m->info.height = m->dec->height;
    if (st->nb_frames > 0 && st->nb_frames <= UINT32_MAX)
        m->info.frame_count = (uint32_t)st->nb_frames;
    r = st->avg_frame_rate;
    m->info.fps = (r.den != 0 && r.num > 0) ? ((double)r.num / (double)r.den) : 15.0;
    if (codec->name != NULL) {
        size_t n = strlen(codec->name);
        if (n >= sizeof(m->info.codec_name)) {
            n = sizeof(m->info.codec_name) - 1u;
        }
        memcpy(m->info.codec_name, codec->name, n);
        m->info.codec_name[n] = '\0';
    }

    *out_movie = m;
    return 0;
}

int ow_movie_open_vfs(const ow_vfs *vfs, const char *rel_path, ow_movie **out_movie)
{
    char os_path[2048];
    if (out_movie) *out_movie = NULL;
    if (vfs == NULL || rel_path == NULL || out_movie == NULL) {
        return -1;
    }
    if (ow_vfs_resolve(vfs, rel_path, os_path, sizeof(os_path), NULL) != 1) {
        return -1;
    }
    return ow_movie_open_path(os_path, out_movie);
}

void ow_movie_close(ow_movie *m)
{
    if (m == NULL) {
        return;
    }
    if (m->sws != NULL) {
        sws_freeContext(m->sws);
    }
    av_frame_free(&m->previous);
    if (m->frame != NULL) {
        av_frame_free(&m->frame);
    }
    if (m->pkt != NULL) {
        av_packet_free(&m->pkt);
    }
    if (m->dec != NULL) {
        avcodec_free_context(&m->dec);
    }
    if (m->fmt != NULL) {
        avformat_close_input(&m->fmt);
    }
    free(m);
}

int ow_movie_get_info(const ow_movie *m, ow_movie_info *out_info)
{
    if (m == NULL || out_info == NULL) {
        return -1;
    }
    *out_info = m->info;
    return 0;
}

int ow_movie_next_frame_rgb24(ow_movie *m, uint8_t *dst_rgb24, size_t dst_cap)
{
    size_t needed;
    int eof = 0;

    if (m == NULL || dst_rgb24 == NULL) {
        return -1;
    }
    needed = (size_t)m->info.width * (size_t)m->info.height * 3u;
    if (dst_cap < needed) {
        return -1;
    }

    for (;;) {
        int rc = avcodec_receive_frame(m->dec, m->frame);
        /* Indeo 5 type 4 consumes a picture interval without producing
         * another image. Preserve it even at EOF and when callers rotate
         * their output buffers. The decoder still receives the packet. */
        if (rc == AVERROR(EAGAIN) && m->hold && m->previous->data[0]) {
            av_frame_move_ref(m->frame, m->previous);
            rc = 0;
        }
        m->hold = 0;
        if (rc == 0) {
            uint8_t *dst_planes[4] = { dst_rgb24, NULL, NULL, NULL };
            int      dst_lines[4]  = { m->info.width * 3, 0, 0, 0 };

            if (m->sws == NULL) {
                m->sws = sws_getContext(m->frame->width, m->frame->height,
                                        (enum AVPixelFormat)m->frame->format,
                                        m->info.width, m->info.height,
                                        AV_PIX_FMT_RGB24,
                                        SWS_BILINEAR, NULL, NULL, NULL);
                if (m->sws == NULL) {
                    return -1;
                }
            }
            rc = sws_scale(m->sws,
                           (const uint8_t *const *)m->frame->data, m->frame->linesize,
                           0, m->frame->height, dst_planes, dst_lines);
            av_frame_unref(m->previous);
            av_frame_move_ref(m->previous, m->frame);
            return rc == m->info.height ? 1 : -1;
        }
        if (rc == AVERROR_EOF) {
            return 0;
        }
        if (rc != AVERROR(EAGAIN)) {
            return -1;
        }
        if (eof) {
            return 0;
        }

        for (;;) {
            rc = av_read_frame(m->fmt, m->pkt);
            if (rc < 0) {
                if (rc != AVERROR_EOF || avcodec_send_packet(m->dec, NULL) < 0) return -1;
                eof = 1;
                break;
            }
            if (m->pkt->stream_index == m->video_stream) {
                /* IV50 has a five-bit sync word (31) and three-bit type. */
                m->hold = m->dec->codec_id == AV_CODEC_ID_INDEO5 &&
                          m->pkt->size == 2 && m->pkt->data[0] == 0x9f;
                rc = avcodec_send_packet(m->dec, m->pkt);
                av_packet_unref(m->pkt);
                if (rc < 0) {
                    return -1;
                }
                break;
            }
            av_packet_unref(m->pkt);
        }
    }
}

/* The GOG AVIs carry MS ADPCM or integer PCM. Keep the mixer independent
 * of the video demux cursor. Reading the short soundtrack once also lets
 * the player skip a clip or replay a portrait without blocking a callback. */
static int append_audio(ow_pcm16 *pcm, size_t *capacity, const AVFrame *frame)
{
    const size_t limit = 16u * 1024u * 1024u / sizeof(int16_t);
    const int planar = av_sample_fmt_is_planar((enum AVSampleFormat)frame->format);
    const enum AVSampleFormat fmt = av_get_packed_sample_fmt((enum AVSampleFormat)frame->format);
    size_t used, count, i;
#if LIBAVUTIL_VERSION_INT >= AV_VERSION_INT(57, 24, 100)
    int channels = frame->ch_layout.nb_channels;
#else
    int channels = frame->channels;
#endif
    if ((channels != 1 && channels != 2) || frame->nb_samples <= 0 ||
        frame->sample_rate < 8000 || frame->sample_rate > 96000 ||
        (fmt != AV_SAMPLE_FMT_S16 && fmt != AV_SAMPLE_FMT_U8)) return -1;
    if (!pcm->frame_count) {
        pcm->sample_rate = (uint32_t)frame->sample_rate;
        pcm->channels = (uint16_t)channels;
        pcm->bits_per_sample = 16;
    }
    if (pcm->sample_rate != (uint32_t)frame->sample_rate ||
        pcm->channels != (uint16_t)channels) return -1;
    used = (size_t)pcm->frame_count * pcm->channels;
    if ((size_t)frame->nb_samples > (limit - used) / pcm->channels) return -1;
    count = (size_t)frame->nb_samples * pcm->channels;
    if (used + count > *capacity) {
        size_t next = *capacity ? *capacity : 16384u;
        int16_t *samples;
        while (next < used + count) next *= 2u;
        samples = (int16_t *)realloc(pcm->samples, next * sizeof *samples);
        if (!samples) return -1;
        pcm->samples = samples;
        *capacity = next;
    }
    for (i = 0; i < count; ++i) {
        const uint8_t *plane = frame->extended_data[planar ? i % pcm->channels : 0];
        size_t index = planar ? i / pcm->channels : i;
        pcm->samples[used + i] = fmt == AV_SAMPLE_FMT_S16
            ? ((const int16_t *)plane)[index]
            : (int16_t)(((int)plane[index] - 128) * 256);
    }
    pcm->frame_count += (uint32_t)frame->nb_samples;
    return 0;
}

int ow_movie_read_pcm16(const ow_movie *m, ow_pcm16 *out)
{
    AVFormatContext *fmt = NULL;
    AVCodecContext *dec = NULL;
    const AVCodec *codec = NULL;
    AVFrame *frame = NULL;
    AVPacket *packet = NULL;
    ow_pcm16 pcm = {0};
    size_t capacity = 0;
    int stream, rc, result = -1;
    if (!out) return -1;
    memset(out, 0, sizeof *out);
    if (!m || !m->fmt->url ||
        avformat_open_input(&fmt, m->fmt->url, NULL, NULL) < 0) return -1;
    if (avformat_find_stream_info(fmt, NULL) < 0) goto done;
    stream = av_find_best_stream(fmt, AVMEDIA_TYPE_AUDIO, -1, -1, &codec, 0);
    if (stream < 0 || !codec) goto done;
    dec = avcodec_alloc_context3(codec);
    frame = av_frame_alloc();
    packet = av_packet_alloc();
    if (!dec || !frame || !packet ||
        avcodec_parameters_to_context(dec, fmt->streams[stream]->codecpar) < 0 ||
        avcodec_open2(dec, codec, NULL) < 0) goto done;
    for (;;) {
        rc = av_read_frame(fmt, packet);
        if (rc == AVERROR_EOF) {
            if (avcodec_send_packet(dec, NULL) < 0) goto done;
        } else if (rc < 0) {
            goto done;
        } else if (packet->stream_index != stream) {
            av_packet_unref(packet);
            continue;
        } else {
            rc = avcodec_send_packet(dec, packet);
            av_packet_unref(packet);
            if (rc < 0) goto done;
        }
        while ((rc = avcodec_receive_frame(dec, frame)) == 0) {
            if (append_audio(&pcm, &capacity, frame) != 0) goto done;
            av_frame_unref(frame);
        }
        if (rc == AVERROR_EOF) break;
        if (rc != AVERROR(EAGAIN)) goto done;
    }
    if (pcm.frame_count) {
        *out = pcm;
        pcm.samples = NULL;
        result = 0;
    }
done:
    free(pcm.samples);
    av_packet_free(&packet);
    av_frame_free(&frame);
    avcodec_free_context(&dec);
    avformat_close_input(&fmt);
    return result;
}

#else

int ow_movie_read_pcm16(const ow_movie *m, ow_pcm16 *out)
{
    (void)m;
    if (out) memset(out, 0, sizeof *out);
    return -2;
}

int ow_movie_is_supported(void)
{
    return 0;
}

int ow_movie_open_path(const char *os_path, ow_movie **out_movie)
{
    (void)os_path;
    if (out_movie != NULL) {
        *out_movie = NULL;
    }
    return -2;
}

int ow_movie_open_vfs(const ow_vfs *vfs, const char *rel_path, ow_movie **out_movie)
{
    (void)vfs;
    (void)rel_path;
    if (out_movie != NULL) {
        *out_movie = NULL;
    }
    return -2;
}

void ow_movie_close(ow_movie *m)
{
    (void)m;
}

int ow_movie_get_info(const ow_movie *m, ow_movie_info *out_info)
{
    (void)m;
    (void)out_info;
    return -2;
}

int ow_movie_next_frame_rgb24(ow_movie *m, uint8_t *dst_rgb24, size_t dst_cap)
{
    (void)m;
    (void)dst_rgb24;
    (void)dst_cap;
    return -2;
}

#endif
