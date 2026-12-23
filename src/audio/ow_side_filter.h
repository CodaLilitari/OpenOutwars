/* ow_side_filter.h - what QMIXER.DLL does to a sound on its way to the ear that is
 * turned away from it. What comes from behind takes that way to both ears, besides
 * the straight one. */
#ifndef OW_SIDE_FILTER_H
#define OW_SIDE_FILTER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The library makes 22,050 frames a second in the game, and its filters are made for
 * that. A mixer that makes more of them has as many filters, one for each that comes
 * between two of the library's. */
#define OW_SIDE_FILTER_RATE  22050u
#define OW_SIDE_FILTER_MOST  8u
#define OW_SIDE_FILTER_PARTS 4u

typedef struct ow_side_filter {
    const float (*parts)[5];
    uint32_t    many; /* so many of them, */
    uint32_t    at;   /* and this one is next */
    float       kept[OW_SIDE_FILTER_MOST][OW_SIDE_FILTER_PARTS][2];
} ow_side_filter;

/* For the left ear (0) or the right one (1): they are not quite the same. Returns 0,
 * or -1 for a rate that is not 22,050 or up to eight times that. */
int ow_side_filter_init(ow_side_filter *f, int right, uint32_t rate);

/* What it makes of frames is added to every other place in out_stereo. */
void ow_side_filter_run(ow_side_filter *f, const float *in, float *out_stereo, uint32_t frames);

#ifdef __cplusplus
}
#endif

#endif /* OW_SIDE_FILTER_H */
