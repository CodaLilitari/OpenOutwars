#ifndef OW_CINEMA_H
#define OW_CINEMA_H

/* Private shell playback state. A zeroed player is empty. */
#include "renderer/ow_movie.h"
#include "standalone/ow_formats.h"
#include "standalone/ow_shell.h"

typedef struct ow_cinema {
    ow_shell_presentation view;
    ow_pcx_image picture;
    ow_movie *decoder;
    struct ow_audio_ctx *audio;
    int slot, sound_attempted;
    double fps;
} ow_cinema;

/* The player owns the current picture and the mixer's voice slot. */
void ow_cinema_close(ow_cinema *p);
int  ow_cinema_open(ow_cinema *p, const ow_vfs *vfs, const char *name,
                    unsigned stage, int card);
void ow_cinema_sound(ow_cinema *p, struct ow_audio_ctx *audio);
/* 1 while playing, 0 on completion, -1 on decode failure. Hold the last
 * picture until closed, so a portrait remains visible when it finishes. */
int  ow_cinema_step(ow_cinema *p, uint32_t dt_ms);
void ow_cinema_draw(const ow_cinema *p, ow_renderer *ren,
                    int x, int y, int width, int height);

#endif
