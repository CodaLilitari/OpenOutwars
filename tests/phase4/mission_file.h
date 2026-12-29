#ifndef OW_TEST_MISSION_FILE_H
#define OW_TEST_MISSION_FILE_H

/* A small mission's file, byte by byte: a flat place, somebody who is played and one point to reach, which wins it.
 * In one for several there are thirty of them, ten for each side. */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct mission_file {
    uint8_t bytes[8192];
    size_t  size;
} mission_file;

static inline void put_bytes(mission_file *f, const void *from, size_t n)
{
    if (f->size + n > sizeof f->bytes) {
        fprintf(stderr, "a mission's file has no room\n");
        abort();
    }
    if (from != NULL) memcpy(f->bytes + f->size, from, n);
    else memset(f->bytes + f->size, 0, n);
    f->size += n;
}

static inline void put_u8(mission_file *f, uint32_t v)
{
    const uint8_t b = (uint8_t)v;
    put_bytes(f, &b, 1u);
}

static inline void put_u16(mission_file *f, uint32_t v)
{
    put_u8(f, v & 0xFFu);
    put_u8(f, v >> 8 & 0xFFu);
}

static inline void put_i32(mission_file *f, int32_t v)
{
    put_u16(f, (uint32_t)v & 0xFFFFu);
    put_u16(f, (uint32_t)v >> 16);
}

static inline void put_text(mission_file *f, const char *s)
{
    const size_t n = strlen(s);
    put_u8(f, (uint32_t)n);
    put_bytes(f, s, n);
}

/* players 0 is a mission for one. kind, options and tech are what it says of a game for several. */
static inline void mission_file_make(mission_file *f, const char *title, int players, int kind, unsigned options, int tech,
                                     const char *line)
{
    const int pilots = players > 0 ? 30 : 1;
    int i;
    f->size = 0u;
    put_text(f, "Mission Builder v1.9");
    put_text(f, title);
    put_i32(f, players > 0);
    put_text(f, "McpOp");
    put_i32(f, players > 0 ? players : 4);
    put_i32(f, kind);
    put_u8(f, options);
    put_i32(f, tech);
    for (i = 0; i < 3; i++) put_i32(f, -1); /* nobody comes along */
    put_i32(f, 1);
    for (i = 0; i < 5; i++) put_i32(f, 0);
    put_text(f, "synth.dpc");
    put_u16(f, 1u);
    put_i32(f, 0);
    put_bytes(f, NULL, 12u);
    for (i = 0; i < 3; i++) put_i32(f, 0); /* models, units, time */
    put_i32(f, 2000);
    put_i32(f, 2000);
    put_i32(f, 0);
    for (i = 0; i < 6; i++) {
        put_i32(f, i % 2 == 0 ? 32000 : -32000);
        put_i32(f, 0);
    }
    put_bytes(f, NULL, 48u); /* the air */
    for (i = 0; i < 4; i++) put_text(f, "");
    put_bytes(f, NULL, 32u);
    put_i32(f, 2000);
    put_i32(f, 2000);
    put_i32(f, 0);
    put_i32(f, 0);
    put_text(f, "");
    put_bytes(f, NULL, 12u);
    put_text(f, line);
    for (i = 0; i < 4; i++) put_text(f, "");
    put_i32(f, 0); /* flags */
    put_i32(f, 0); /* counters */
    put_i32(f, 1); /* the first unit is at the first point */
    put_text(f, "Goal");
    put_i32(f, 1);
    put_i32(f, 0);
    put_i32(f, 4);
    put_i32(f, 0);
    put_i32(f, 0);
    put_i32(f, 1); /* and then it is won */
    put_text(f, "Win");
    put_i32(f, 0);
    put_i32(f, 6);
    for (i = 0; i < 4; i++) put_i32(f, 0);
    put_i32(f, 1);
    put_text(f, "N0");
    put_i32(f, 0);
    put_i32(f, 60);
    put_i32(f, 0);
    put_i32(f, 15);
    put_i32(f, 20);
    put_u8(f, 0u);
    put_i32(f, 0); /* objects */
    put_i32(f, pilots);
    for (i = 0; i < pilots; i++) {
        put_text(f, "Pilot");
        put_i32(f, 1);
        put_i32(f, 5);
        put_text(f, "inf_ma.dpc");
        put_u16(f, 100u);
        put_i32(f, i / 10);
        put_i32(f, i % 10 * 30);
        put_i32(f, -100 * (i / 10));
        for (int k = 0; k < 4; k++) put_i32(f, 0);
        put_i32(f, 0);
        put_u8(f, 0x21u);
        put_bytes(f, NULL, 8u);
        /* He goes from point to point, and the first of them is in his list then (0x482940). */
        put_i32(f, i == 0);
        if (i > 0) continue;
        put_i32(f, -1);
        put_i32(f, 0);
        put_i32(f, 3);
        put_i32(f, 1);
        put_i32(f, 0);
        put_bytes(f, NULL, 28u);
    }
    put_i32(f, 0); /* pickups */
}

static inline int mission_file_write(const mission_file *f, const char *path)
{
    FILE *to = fopen(path, "wb");
    int ok;
    if (to == NULL) return -1;
    ok = fwrite(f->bytes, 1u, f->size, to) == f->size;
    return fclose(to) == 0 && ok ? 0 : -1;
}

#endif /* OW_TEST_MISSION_FILE_H */
