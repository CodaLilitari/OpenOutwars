/* ow_wav_stream.c - a RIFF/WAVE file that is decoded as it plays */
#include "audio/ow_wav_stream.h"

#include "audio/ow_msadpcm.h"

#include <SDL3/SDL_audio.h>
#include <stdlib.h>
#include <string.h>

enum { STREAM_FRAMES = 1024 }; /* so many at a time, or the block that has more */

struct ow_wav_stream {
    uint8_t         *bytes;
    ow_wave_format   format;
    const uint8_t   *data;    /* in there: what is to be played, */
    size_t           size;
    size_t           at;      /* and how far that has been decoded */
    size_t           piece;   /* the bytes that are decoded at a time */
    uint32_t         frames;  /* how many frames it has, */
    uint32_t         left;    /* and how many of them are still to come */
    int              direct_pcm;
    int              loops;
    int              over;    /* there is nothing more to put in */
    SDL_AudioStream *turns;   /* into the other rate and two sides */
};

void ow_wav_stream_close(ow_wav_stream *s)
{
    if (s == NULL) return;
    if (s->turns != NULL) SDL_DestroyAudioStream(s->turns);
    free(s->bytes);
    free(s);
}

int ow_wav_stream_open(ow_wav_stream **out, uint8_t *bytes, size_t size, uint32_t rate, int loops)
{
    ow_wav_stream *s;
    SDL_AudioSpec from, to;
    uint32_t in_block = 1u;
    size_t blocks;
    if (out != NULL) *out = NULL;
    s = out != NULL && bytes != NULL && rate > 0u ? (ow_wav_stream *)calloc(1u, sizeof *s) : NULL;
    if (s == NULL) {
        free(bytes);
        return -1;
    }
    s->bytes = bytes;
    s->loops = loops;
    if (ow_wav_parse(bytes, size, &s->format, &s->data, &s->size) != 0 || s->format.block_align == 0u ||
        s->format.sample_rate == 0u || s->format.channels < 1u || s->format.channels > 2u) {
        ow_wav_stream_close(s);
        return -1;
    }
    if (s->format.format_tag == 2u) in_block = s->format.samples_per_block;
    blocks = s->size / s->format.block_align;
    if (in_block == 0u || blocks == 0u || blocks > UINT32_MAX / in_block) {
        ow_wav_stream_close(s);
        return -1;
    }
    s->frames = (uint32_t)blocks * in_block;
    if (s->format.fact_samples > 0u && s->format.fact_samples < s->frames) s->frames = s->format.fact_samples;
    s->format.fact_samples = 0u; /* of the whole file; here it is decoded in pieces */
    s->left  = s->frames;
    s->piece = (size_t)((STREAM_FRAMES + in_block - 1u) / in_block) * s->format.block_align;
    memset(&from, 0, sizeof from);
    /* HD streams are already interleaved PCM16. Feeding them directly
     * avoids a decode allocation in each 1024-frame mixer callback. */
    s->direct_pcm = s->format.format_tag == 1u && s->format.bits_per_sample == 16u &&
                    s->format.block_align == s->format.channels * 2u;
    from.format   = s->direct_pcm ? SDL_AUDIO_S16LE : SDL_AUDIO_S16;
    from.channels = (int)s->format.channels;
    from.freq     = (int)s->format.sample_rate;
    to          = from;
    to.format   = SDL_AUDIO_F32;
    to.channels = 2;
    to.freq     = (int)rate;
    s->turns = SDL_CreateAudioStream(&from, &to);
    if (s->turns == NULL) {
        ow_wav_stream_close(s);
        return -1;
    }
    *out = s;
    return 0;
}

int ow_wav_stream_sides(const ow_wav_stream *s) { return s != NULL ? (int)s->format.channels : 0; }

/* Decodes the next piece. Returns 0 when there is none. */
static int stream_goes_on(ow_wav_stream *s)
{
    ow_pcm16 pcm;
    size_t n;
    int put;
    if (s->left == 0u) {
        if (!s->loops) return 0;
        s->at   = 0u;
        s->left = s->frames;
    }
    n = s->size - s->at < s->piece ? s->size - s->at : s->piece;
    if (s->direct_pcm) {
        uint32_t frames = (uint32_t)(n / s->format.block_align);
        if (frames > s->left) frames = s->left;
        if (!frames || !SDL_PutAudioStreamData(s->turns, s->data + s->at,
                                               (int)(frames * s->format.block_align))) return 0;
        s->at += n;
        s->left -= frames;
        return 1;
    }
    memset(&pcm, 0, sizeof pcm);
    if (ow_wave_decode_raw_pcm16(&s->format, s->data + s->at, n, &pcm) != 0) return 0;
    if (pcm.frame_count > s->left) pcm.frame_count = s->left;
    put = pcm.frame_count > 0u &&
          SDL_PutAudioStreamData(s->turns, pcm.samples, (int)(pcm.frame_count * pcm.channels * sizeof pcm.samples[0]));
    s->at += n;
    s->left -= pcm.frame_count;
    ow_pcm16_free(&pcm);
    return put;
}

uint32_t ow_wav_stream_read(ow_wav_stream *s, float *out_stereo, uint32_t frames)
{
    const int each = 2 * (int)sizeof(float);
    uint32_t done = 0u;
    if (s == NULL || out_stereo == NULL) return 0u;
    while (done < frames) {
        const int want = (int)(frames - done) * each;
        int got;
        while (!s->over && SDL_GetAudioStreamAvailable(s->turns) < want)
            if (!stream_goes_on(s)) {
                s->over = 1;
                (void)SDL_FlushAudioStream(s->turns);
            }
        got = SDL_GetAudioStreamData(s->turns, out_stereo + 2u * done, want);
        if (got < each) break;
        done += (uint32_t)(got / each);
    }
    return done;
}
