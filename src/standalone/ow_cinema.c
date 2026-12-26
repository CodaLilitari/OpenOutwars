#include "standalone/ow_cinema.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(OW_STANDALONE_HAVE_AUDIO) && OW_STANDALONE_HAVE_AUDIO
#include "audio/ow_audio.h"
#endif

void ow_cinema_close(ow_cinema *p)
{
#if defined(OW_STANDALONE_HAVE_AUDIO) && OW_STANDALONE_HAVE_AUDIO
    if (p->audio) ow_audio_voice_free(p->audio, p->slot);
#endif
#if defined(OW_HAVE_FFMPEG) && OW_HAVE_FFMPEG
    ow_movie_close(p->decoder);
#endif
    ow_pcx_free(&p->picture);
    memset(p, 0, sizeof *p);
}

#if defined(OW_HAVE_FFMPEG) && OW_HAVE_FFMPEG
static int open_video(ow_cinema *p, const ow_vfs *vfs, const char *path)
{
    ow_movie_info info;
    size_t bytes;
    if (ow_movie_open_vfs(vfs, path, &p->decoder) ||
        ow_movie_get_info(p->decoder, &info) ||
        info.width <= 0 || info.width > 4096 || info.height <= 0 || info.height > 4096 ||
        !(info.fps > 0.0 && info.fps <= 240.0)) return 0;
    p->fps = info.fps;
    p->view.frames = info.frame_count;
    p->picture.width = info.width;
    p->picture.height = info.height;
    bytes = (size_t)info.width * (size_t)info.height * 3u;
    p->picture.rgb24 = (uint8_t *)malloc(bytes);
    return p->picture.rgb24 && ow_movie_next_frame_rgb24(p->decoder, p->picture.rgb24, bytes) == 1;
}
#endif

int ow_cinema_open(ow_cinema *p, const ow_vfs *vfs, const char *name,
                   unsigned stage, int card)
{
    char path[160];
    int opened = 0;
    ow_cinema_close(p);
    if (!vfs || !name || !*name || strlen(name) >= sizeof p->view.name) return 0;
    snprintf(path, sizeof path, "%s/%s", card ? "shelldb/cards" : "movies", name);
    if (card) {
        opened = ow_pcx_load_shell(vfs, NULL, path, &p->picture) == 0;
        p->view.frames = 1;
    }
#if defined(OW_HAVE_FFMPEG) && OW_HAVE_FFMPEG
    else opened = open_video(p, vfs, path);
#endif
    if (!opened) {
        ow_cinema_close(p);
        return 0;
    }
    memcpy(p->view.name, name, strlen(name) + 1);
    p->view.stage = stage;
    p->view.frame = 1;
    return 1;
}

void ow_cinema_sound(ow_cinema *p, struct ow_audio_ctx *audio)
{
#if defined(OW_HAVE_FFMPEG) && OW_HAVE_FFMPEG && defined(OW_STANDALONE_HAVE_AUDIO) && OW_STANDALONE_HAVE_AUDIO
    /* External voice IDs are distinct from internal slot indices. */
    const int id = 0x415649;
    ow_pcm16 pcm;
    if (!p->decoder || !audio || p->sound_attempted) return;
    p->sound_attempted = 1;
    if (ow_movie_read_pcm16(p->decoder, &pcm)) return;
    p->slot = ow_audio_voice_load_pcm16(audio, &pcm, p->view.name, id);
    free(pcm.samples);
    if (p->slot < 0) return;
    if (ow_audio_voice_play(audio, id) != 0) {
        ow_audio_voice_free(audio, p->slot);
        return;
    }
    p->audio = audio;
    p->view.audio = 1;
#else
    (void)p;
    (void)audio;
#endif
}

int ow_cinema_step(ow_cinema *p, uint32_t dt_ms)
{
    if (!p->view.frame || p->view.finished) return 0;
    p->view.elapsed_ms += dt_ms;
    if (!p->decoder) {
        /* Both calls to the retail title wait use 4.0f (0x4BEEED, 0x4BEF98). */
        if (p->view.elapsed_ms < 4000u) return 1;
    }
#if defined(OW_HAVE_FFMPEG) && OW_HAVE_FFMPEG
    else {
        const size_t bytes = (size_t)p->picture.width * (size_t)p->picture.height * 3u;
        double due = (double)p->view.elapsed_ms * p->fps / 1000.0;
        while (due >= (double)p->view.frame) {
            int rc = ow_movie_next_frame_rgb24(p->decoder, p->picture.rgb24, bytes);
            if (rc <= 0) {
                p->view.finished = 1;
                return rc;
            }
            p->view.frame++;
        }
        return 1;
    }
#endif
    p->view.finished = 1;
    return 0;
}

void ow_cinema_draw(const ow_cinema *p, ow_renderer *ren,
                    int x, int y, int width, int height)
{
    const ow_pcx_image *image = &p->picture;
    if (!image->rgb24 || width <= 0 || height <= 0) return;
    if (p->view.stage) {
        /* Center full-screen cards and movies, preserving their aspect ratio. */
        if (width * image->height > height * image->width) {
            int w = height * image->width / image->height;
            x += (width - w) / 2;
            width = w;
        } else {
            int h = width * image->height / image->width;
            y += (height - h) / 2;
            height = h;
        }
    }
    ow_renderer_upload_movie_rgb24(ren, image->rgb24, image->width, image->height,
                                  x, y, width, height);
}
