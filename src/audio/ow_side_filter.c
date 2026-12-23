/* ow_side_filter.c - what QMIXER.DLL does to a sound on its way to the ear that is
 * turned away from it */
#include "audio/ow_side_filter.h"

#include <math.h>
#include <string.h>

/* As the library has them for 22,050 frames a second, in 16,384ths and 8,192ths. Three
 * parts look only at what they have made before, 0x1800DD20, and turn the sound round
 * and take away what is above 4,500 Hz. The last one, 0x1800E1F0, takes away what is
 * below a hundred. Of each: how much of what comes in now, one frame ago and two, and
 * how much less of what has been made one frame ago and two. */
#define A(in, one, two)                {(in) / 16384.0f, 0.0f, 0.0f, (one) / 16384.0f, (two) / 16384.0f}
#define B(in, in_one, in_two, one, two) \
    {(in) / 8192.0f, (in_one) / 8192.0f, (in_two) / 8192.0f, (one) / 8192.0f, (two) / 8192.0f}
static const float PARTS[2][OW_SIDE_FILTER_PARTS][5] = {
    {A(-6649, -13357, 7591), A(6649, -9240, 12606), A(6649, -25862, 11234), B(7996, -15993, 7996, -15988, 7805)},
    {A(-5898, -17730, 11341), A(5898, -10412, 13627), A(5898, -27642, 12627), B(7996, -15993, 7996, -15988, 7805)},
};
#undef A
#undef B

int ow_side_filter_init(ow_side_filter *f, int right, uint32_t rate)
{
    if (f == NULL || rate == 0u || rate % OW_SIDE_FILTER_RATE != 0u || rate / OW_SIDE_FILTER_RATE > OW_SIDE_FILTER_MOST)
        return -1;
    memset(f, 0, sizeof *f);
    f->parts = PARTS[right != 0];
    f->many  = rate / OW_SIDE_FILTER_RATE;
    return 0;
}

void ow_side_filter_run(ow_side_filter *f, const float *in, float *out_stereo, uint32_t frames)
{
    uint32_t i, k;
    float most = 0.0f;
    for (i = 0u; i < frames; i++) {
        float (*kept)[2] = f->kept[f->at];
        float v = in[i];
        for (k = 0u; k < OW_SIDE_FILTER_PARTS; k++) {
            const float *p  = f->parts[k];
            const float now = p[0] * v + kept[k][0];
            kept[k][0]      = p[1] * v - p[3] * now + kept[k][1];
            kept[k][1]      = p[2] * v - p[4] * now;
            v = now;
        }
        out_stereo[2u * i] += v;
        most  = fmaxf(most, fabsf(v) + fabsf(in[i]));
        f->at = f->at + 1u < f->many ? f->at + 1u : 0u;
    }
    if (most < 1e-9f) memset(f->kept, 0, sizeof f->kept); /* nothing is left of it that anybody could hear */
}
