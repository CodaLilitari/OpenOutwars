/* ow_wav_stream.h - a RIFF/WAVE file that is decoded as it plays. The original has
 * the music of its fights and its ambiences in such files, up to a minute and a half
 * long, and decodes them as they play as well. */
#ifndef OW_WAV_STREAM_H
#define OW_WAV_STREAM_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ow_wav_stream ow_wav_stream;

/* Plays the file in those bytes, which are its own from then on (free()), at rate and
 * on two sides, once or round and round. Returns 0, or -1 when it is no such file. */
int  ow_wav_stream_open(ow_wav_stream **out, uint8_t *bytes, size_t size, uint32_t rate, int loops);
void ow_wav_stream_close(ow_wav_stream *s);

/* 1 or 2, as the file has them */
int  ow_wav_stream_sides(const ow_wav_stream *s);

/* The next frames of it. Fewer than asked for means that it is over. */
uint32_t ow_wav_stream_read(ow_wav_stream *s, float *out_stereo, uint32_t frames);

#ifdef __cplusplus
}
#endif

#endif /* OW_WAV_STREAM_H */
