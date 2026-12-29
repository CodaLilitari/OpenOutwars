#ifndef OW_PEAK_LIMITER_H
#define OW_PEAK_LIMITER_H

#include <stdint.h>

/* A final stereo stage, independent of the sample rate of each source.
 * Delay is 8 frames for the interpolator and 127 for the gain envelope. */
enum { OW_LIMITER_DELAY = 135 };

typedef struct ow_peak_limiter {
    float samples[256][2];
    float coeff[3][16];
    float reduction[128];
    double sum;
    float envelope;
    uint32_t next;
} ow_peak_limiter;

void ow_peak_limiter_init(ow_peak_limiter *lim);
void ow_peak_limiter_process(ow_peak_limiter *lim, float *stereo, uint32_t count);

#endif
