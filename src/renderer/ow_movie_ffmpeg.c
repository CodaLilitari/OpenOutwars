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
    if (m->pkt == NULL || m->frame == NULL || m->dec->width <= 0 || m->dec->height <= 0) {
        ow_movie_close(m);
        return -1;
    }

    m->info.width  = m->dec->width;
    m->info.height = m->dec->height;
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
            sws_scale(m->sws,
                      (const uint8_t *const *)m->frame->data, m->frame->linesize,
                      0, m->frame->height, dst_planes, dst_lines);
            av_frame_unref(m->frame);
            return 1;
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
                eof = 1;
                (void)avcodec_send_packet(m->dec, NULL);
                break;
            }
            if (m->pkt->stream_index == m->video_stream) {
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

#else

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
