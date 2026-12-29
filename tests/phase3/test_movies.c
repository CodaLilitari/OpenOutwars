/* Decode the GOG movie set independently of the front end or graphics driver. */
#include "renderer/ow_movie.h"
#include "audio/ow_msadpcm.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned movies, pictures;
static uint64_t audio_frames;

static void check(int ok, const char *file, const char *what)
{
    if (ok) return;
    fprintf(stderr, "FAIL %s: %s\n", file, what);
    exit(EXIT_FAILURE);
}

static void play(const ow_vfs *vfs, const char *name, int width, int height, unsigned channels)
{
    ow_movie *m = NULL;
    ow_movie_info info;
    ow_pcm16 pcm = {0};
    char file[128];
    unsigned frames = 0;
    size_t bytes, i;
    int ret, peak = 0;
    uint8_t *rgb;

    snprintf(file, sizeof file, "movies/%s.avi", name);
    check(ow_movie_open_vfs(vfs, file, &m) == 0 && m, file, "open");
    check(ow_movie_get_info(m, &info) == 0 && !strcmp(info.codec_name, "indeo5") &&
          info.width == width && info.height == height && info.fps == 15.0,
          file, "video format");
    bytes = (size_t)width * (size_t)height * 3u;
    rgb = (uint8_t *)malloc(bytes);
    check(rgb && ow_movie_next_frame_rgb24(m, rgb, bytes - 1u) < 0, file, "short buffer");
    check(ow_movie_next_frame_rgb24(m, rgb, bytes) == 1, file, "first frame");
    frames++;
    /* A separate sound pass must leave even an in-progress video intact. */
    check(ow_movie_read_pcm16(m, &pcm) == 0 && pcm.samples && pcm.frame_count,
          file, "sound decode");
    check(pcm.sample_rate == 22050u && pcm.bits_per_sample == 16 && pcm.channels == channels,
          file, "sound format");
    for (i = 0; i < (size_t)pcm.frame_count * channels; i++) {
        int level = abs((int)pcm.samples[i]);
        if (level > peak) peak = level;
    }
    free(pcm.samples);
    if (!strcmp(name, "oasis01")) {
        uint8_t *again = (uint8_t *)calloc(bytes, 1u);
        check(again && ow_movie_next_frame_rgb24(m, again, bytes) == 1 &&
              memcmp(rgb, again, bytes) == 0, file, "second picture must hold the first");
        free(again);
        frames++;
    }
    while ((ret = ow_movie_next_frame_rgb24(m, rgb, bytes)) == 1) {
        check(++frames <= 2000u, file, "unterminated video");
    }
    check(ret == 0 && ow_movie_next_frame_rgb24(m, rgb, bytes) == 0, file, "end of stream");
    free(rgb);
    ow_movie_close(m);
    printf("%-12s video %4u/%4u audio %7u peak %d\n", name, frames,
           (unsigned)info.frame_count, (unsigned)pcm.frame_count, peak);
    check(frames == info.frame_count, file, "incomplete picture count");
    check(peak > 0, file, "silent track");
    /* 22050 Hz / 15 fps. The AVI block lengths round MS ADPCM to 1012 samples. */
    check(pcm.frame_count + 1012u >= frames * 1470u &&
          pcm.frame_count <= frames * 1470u + 1012u, file, "sound duration");
    pictures += frames;
    audio_frames += pcm.frame_count;
    movies++;
}

int main(void)
{
    static const char *const events[] = {
        "mikhal01", "oasis01", "oasis04", "oasis07", "anubis01", "anubis05",
        "rag01", "rag06", "jug01", "jug03_a", "jug03_b", "dead01",
        "dead01_b", "dead04_a", "dead04_b"
    };
    static const char *const portraits[] = {
        "mik01", "oasis1", "oasis2", "oasis3", "oasis4", "oasis5", "oasis6", "oasis7",
        "anub01", "anub02", "anub03", "anub04", "anub05",
        "rag01", "rag02", "rag03", "rag04", "rag05", "rag06",
        "jug01", "jug02", "jug03", "dead01", "dead02", "dead03", "dead04", "standin"
    };
    const char *root = getenv("OW_TEST_GAME_DIR");
    ow_vfs *vfs = NULL;
    ow_movie *missing = NULL;
    size_t i;
    if (!root || !*root || !ow_movie_is_supported()) {
        puts("Movie test requires a retail install and FFmpeg.");
        return 77;
    }
    check(ow_vfs_mount(&vfs, root, NULL) == OW_VFS_OK, "VFS", "mount");
    check(ow_movie_open_vfs(vfs, "movies/no-such.avi", &missing) < 0 && !missing,
          "VFS", "missing file");
    for (i = 0; i < sizeof events / sizeof events[0]; i++)
        play(vfs, events[i], 320, 196, !strcmp(events[i], "dead01_b") ? 1u : 2u);
    for (i = 0; i < sizeof portraits / sizeof portraits[0]; i++) {
        char name[16];
        snprintf(name, sizeof name, "%sb", portraits[i]);
        play(vfs, name, 96, 128, 1);
        snprintf(name, sizeof name, "%sd", portraits[i]);
        play(vfs, name, 96, 128, 1);
    }
    play(vfs, "msopen", 320, 240, 1);
    play(vfs, "title", 320, 196, 2);
    ow_vfs_unmount(vfs);
    printf("%u movies, %u pictures, %llu PCM frames\n",
           movies, pictures, (unsigned long long)audio_frames);
    check(movies == 71u && pictures == 14463u, "GOG", "incomplete movie set");
    return EXIT_SUCCESS;
}
