#include "audio/ow_peak_limiter.h"

#include <math.h>
#include <string.h>

void ow_peak_limiter_init(ow_peak_limiter *lim)
{
    const double pi = 3.141592653589793;
    memset(lim, 0, sizeof *lim);
    /* Quarter-sample phases of a Hann-windowed sinc, normalized at DC. */
    for (int q = 0; q < 3; ++q) {
        double sum = 0.0;
        for (int k = 0; k < 16; ++k) {
            double x = pi * ((double)k - 7.0 - (double)(q + 1) * 0.25);
            double w = (sin(x) / x) * (0.5 + 0.5 * cos(x / 8.0));
            lim->coeff[q][k] = (float)w;
            sum += w;
        }
        for (int k = 0; k < 16; ++k) lim->coeff[q][k] = (float)(lim->coeff[q][k] / sum);
    }
}

/* Estimate the maximum in the interval [now - 8, now - 7) across both
 * channels. Only the detector is oversampled. The signal stays untouched
 * below threshold, apart from the same fixed delay in each channel. */
static float local_peak(const ow_peak_limiter *lim, uint32_t now)
{
    const float *x = lim->samples[(now - 8u) & 255u];
    float peak = fmaxf(fabsf(x[0]), fabsf(x[1]));
    for (int q = 0; q < 3; ++q) {
        float a = 0.0f, b = 0.0f;
        for (uint32_t k = 0; k < 16u; ++k) {
            const float *s = lim->samples[(now - 15u + k) & 255u];
            a += lim->coeff[q][k] * s[0];
            b += lim->coeff[q][k] * s[1];
        }
        peak = fmaxf(peak, fmaxf(fabsf(a), fabsf(b)));
    }
    return peak;
}

void ow_peak_limiter_process(ow_peak_limiter *lim, float *stereo, uint32_t count)
{
    /* At 44.1 kHz the release time constant is about 113 ms. A peak
     * contributes to all 128 gain samples used for its output frame,
     * so the sample bound is 0.87 / 0.9998^127 < 0.893. Reserve the
     * remaining headroom for inter-sample peaks. */
    for (uint32_t n = 0; n < count; ++n, stereo += 2) {
        uint32_t i = lim->next, slot = i & 127u;
        const float *out = lim->samples[(i - OW_LIMITER_DELAY) & 255u];
        float reduction, gain;
        lim->samples[i][0] = stereo[0];
        lim->samples[i][1] = stereo[1];
        lim->envelope = fmaxf(local_peak(lim, i), lim->envelope * 0.9998f);
        if (lim->envelope <= 0.87f) {
            lim->envelope = 0.0f;
            reduction = 0.0f;
        } else {
            reduction = 1.0f - 0.87f / lim->envelope;
        }
        lim->sum += (double)reduction - (double)lim->reduction[slot];
        lim->reduction[slot] = reduction;
        gain = (float)(1.0 - lim->sum / 128.0);
        stereo[0] = out[0] * gain;
        stereo[1] = out[1] * gain;
        lim->next = (i + 1u) & 255u;
    }
}
