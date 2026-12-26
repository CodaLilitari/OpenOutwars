#ifndef OW_MOVIE_H
#define OW_MOVIE_H

#include "vfs/ow_vfs.h"
#include "audio/ow_msadpcm.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ow_movie ow_movie;

typedef struct ow_movie_info {
    int32_t width;
    int32_t height;
    double  fps;
    uint32_t frame_count; /* 0 if not advertised by the container */
    char    codec_name[32];
} ow_movie_info;

/* Open an AVI cutscene (e.g. Indeo 5 IV50) via OS path or VFS.
 * Returns 0 on success, -2 if FFmpeg support is disabled, -1 on error. */
int  ow_movie_open_path(const char *os_path, ow_movie **out_movie);
int  ow_movie_open_vfs(const ow_vfs *vfs, const char *rel_path, ow_movie **out_movie);
void ow_movie_close(ow_movie *m);

int  ow_movie_get_info(const ow_movie *m, ow_movie_info *out_info);

/* Decode the next video frame into caller-provided RGB24 buffer
 * (size >= width * height * 3 bytes).
 * Returns: 1 = frame decoded, 0 = end-of-stream, <0 = error. */
int  ow_movie_next_frame_rgb24(ow_movie *m, uint8_t *dst_rgb24, size_t dst_cap);

/* Decode the soundtrack of a local movie independently from video playback.
 * Supports the mono/stereo MS ADPCM and integer PCM used by the retail AVIs.
 * The caller owns out->samples on success and can free it with free(). */
int  ow_movie_read_pcm16(const ow_movie *m, ow_pcm16 *out);

/* Returns 1 if compiled with FFmpeg IV50 decoding enabled, 0 otherwise. */
int  ow_movie_is_supported(void);

#ifdef __cplusplus
}
#endif

#endif /* OW_MOVIE_H */
