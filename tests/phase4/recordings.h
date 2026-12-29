/* recordings.h - the small recordings in traces/emulated/, for the tests that play them again
 * (test_recordings.c, and test_network_games.c for those of whole network games) */
#ifndef OW_TEST_RECORDINGS_H
#define OW_TEST_RECORDINGS_H

#include "standalone/ow_trace_replay.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <process.h>
#define own_number() ((long)_getpid())
#else
#include <unistd.h>
#define own_number() ((long)getpid())
#endif

#ifndef OW_TEST_RECORDINGS_DIR
#define OW_TEST_RECORDINGS_DIR "traces/emulated"
#endif

enum { MOST = 3000, CHANGE = 4096, NET = 2048, LINE = 16384, STEPS = 26, HEARD = 30 };

static int g_checks, g_bad;

#define CHECK(cond, ...)                       \
    do {                                       \
        g_checks++;                            \
        if (!(cond)) {                         \
            g_bad++;                           \
            fprintf(stderr, "FAIL ");          \
            fprintf(stderr, __VA_ARGS__);      \
            fputc('\n', stderr);               \
        }                                      \
    } while (0)

/* ---- the files ------------------------------------------------------------ */

typedef struct recording {
    char     name[64], mission[64];
    uint32_t count;                 /* updates */
    int      driver;
    uint32_t at_load, after_load, first;
    int      whole[2];              /* his hit points and armour before each update, or 0 */
    char     change[CHANGE];        /* what is changed in the mission's file */
    char     net[NET];              /* of a network game: what stands after net= in the header of its recording */
    int64_t  keys[MOST][3];         /* with the mouse */
    int64_t  steps[MOST][2];        /* the times there are: 70ths of a second, microseconds */
    int64_t  clock[MOST][1];        /* what the mission's clock moved besides */
    int64_t  draws[MOST][1];        /* random numbers until the next update */
    int64_t  moves[MOST][1];        /* the first of them, for what moves in the picture. -1: there was none */
    uint16_t lines[MOST];
    uint16_t heard[MOST];           /* of the sounds of every 30 updates */
    uint8_t  times[MOST];           /* which of the steps */
    uint32_t keys_n, steps_n, times_n, clock_n, draws_n, moves_n, lines_n, heard_n;
} recording;

static inline char *read_file(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    char *data = NULL;
    long n;
    if (f == NULL) return NULL;
    if (fseek(f, 0, SEEK_END) == 0 && (n = ftell(f)) >= 0 && fseek(f, 0, SEEK_SET) == 0 &&
        (data = malloc((size_t)n + 1u)) != NULL) {
        *size = fread(data, 1u, (size_t)n, f);
        data[*size] = '\0';
    }
    fclose(f);
    return data;
}

/* The values of one line: each is width numbers with commas between them, those
 * at its end left out when they are 0, and *N when it comes N times. */
static inline int take_values(const char *p, int width, int64_t *out, uint32_t *n)
{
    while (*p != '\0') {
        int64_t v[3] = {0, 0, 0};
        uint32_t times = 1u;
        char *end;
        int i;
        for (i = 0; i < width; i++) {
            v[i] = strtoll(p, &end, 0);
            if (end == p) return 0;
            p = end;
            if (*p != ',') break;
            if (i + 1 < width) p++;
        }
        if (*p == '*') {
            times = (uint32_t)strtoul(p + 1, &end, 10);
            p = end;
        }
        if (times == 0u || times > MOST - *n) return 0;
        while (times-- > 0u) memcpy(out + (size_t)width * (*n)++, v, (size_t)width * sizeof *v);
        if (*p != ' ' && *p != '\0') return 0;
        while (*p == ' ') p++;
    }
    return 1;
}

/* A letter for each update, and *N as above */
static inline int take_times(const char *p, recording *r)
{
    while (*p != '\0') {
        const int step = *p++ - 'a';
        uint32_t times = 1u;
        if (step < 0 || step >= STEPS || (uint32_t)step >= r->steps_n) return 0;
        if (*p == '*') {
            char *end;
            times = (uint32_t)strtoul(p + 1, &end, 10);
            p = end;
        }
        if (times == 0u || times > MOST - r->times_n) return 0;
        while (times-- > 0u) r->times[r->times_n++] = (uint8_t)step;
    }
    return 1;
}

static inline int take_hashes(const char *p, uint16_t *out, uint32_t *n)
{
    for (; *p != '\0'; p += 4) {
        char four[5] = {p[0], p[0] ? p[1] : '\0', p[0] && p[1] ? p[2] : '\0', '\0', '\0'};
        char *end;
        if (strlen(four) != 3u || p[3] == '\0' || *n >= MOST) return 0;
        four[3] = p[3];
        out[(*n)++] = (uint16_t)strtoul(four, &end, 16);
        if (*end != '\0') return 0;
    }
    return 1;
}

/* The next recording of a file that is all in memory. Returns NULL at its end;
 * *good is 0 when it makes no sense. */
static inline char *next_recording(char *text, recording *r, int *good)
{
    int got = 0;
    memset(r, 0, sizeof *r);
    while (*text != '\0') {
        char *line = text, *end = strpbrk(line, "\r\n");
        if (end != NULL) {
            if (strncmp(line, "mission ", 8) == 0 && got) return text;
            *end = '\0';
            text = end + 1;
        } else {
            text = line + strlen(line);
        }
        if (line[0] == '\0' || line[0] == '#') continue;
        if (strncmp(line, "mission ", 8) == 0) {
            int name = 0;
            got = sscanf(line, "mission %63s %u driver %d at_load %x after_load %x first %x %n", r->mission, &r->count,
                         &r->driver, &r->at_load, &r->after_load, &r->first, &name) == 6 && name > 0;
            line += name;
            if (got && sscanf(line, "whole %d,%d %n", &r->whole[0], &r->whole[1], &name) == 2) line += name;
            got = got && sscanf(line, "name %63s", r->name) == 1;
            *good = *good && got && r->count > 0u && r->count <= MOST;
        } else if (strncmp(line, "change ", 7) == 0) {
            const size_t had = strlen(r->change);
            *good = *good && had + strlen(line + 7) + 2u < sizeof r->change;
            if (*good) snprintf(r->change + had, sizeof r->change - had, "%s%s", had ? " " : "", line + 7);
        } else if (strncmp(line, "net ", 4) == 0) {
            *good = *good && strlen(line + 4) < sizeof r->net;
            if (*good) snprintf(r->net, sizeof r->net, "%s", line + 4);
        } else if (strncmp(line, "keys ", 5) == 0) {
            *good = *good && take_values(line + 5, 3, &r->keys[0][0], &r->keys_n);
        } else if (strncmp(line, "times ", 6) == 0) {
            *good = *good && take_times(line + 6, r);
        } else if (strncmp(line, "steps ", 6) == 0) {
            *good = *good && take_values(line + 6, 2, &r->steps[0][0], &r->steps_n);
        } else if (strncmp(line, "clock ", 6) == 0) {
            *good = *good && take_values(line + 6, 1, &r->clock[0][0], &r->clock_n);
        } else if (strncmp(line, "draws ", 6) == 0) {
            *good = *good && take_values(line + 6, 1, &r->draws[0][0], &r->draws_n);
        } else if (strncmp(line, "moves ", 6) == 0) {
            *good = *good && take_values(line + 6, 1, &r->moves[0][0], &r->moves_n);
        } else if (strncmp(line, "lines ", 6) == 0) {
            *good = *good && take_hashes(line + 6, r->lines, &r->lines_n);
        } else if (strncmp(line, "heard ", 6) == 0) {
            *good = *good && take_hashes(line + 6, r->heard, &r->heard_n);
        } else {
            *good = 0;
        }
        if (!*good) return text;
    }
    return got ? text : NULL;
}

static inline uint32_t fnv(uint32_t h, const char *text)
{
    for (; text != NULL && *text != '\0'; text++) h = (h ^ (uint8_t)*text) * 0x01000193u;
    return h;
}

static inline uint32_t draw(uint32_t state, int64_t count)
{
    while (count-- > 0) state = state * 0x41C64E6Du + 0x3039u;
    return state;
}

/* Its keys, times and random numbers as the frames of a trace. Returns 0 without memory. */
static inline int recording_frames(const recording *r, ow_trace_file *trace)
{
    uint32_t i, state = r->first;
    int32_t clock = 0;
    trace->frame_count = r->count;
    trace->frames = calloc(r->count, sizeof *trace->frames);
    if (trace->frames == NULL) return 0;
    for (i = 0u; i < r->count; i++) {
        ow_trace_frame *fr = &trace->frames[i];
        fr->tick = i;
        fr->actions = (uint64_t)r->keys[i][0];
        fr->mouse_dx = (int32_t)r->keys[i][1];
        fr->mouse_dy = (int32_t)r->keys[i][2];
        fr->dt_ticks = (int32_t)r->steps[r->times[i]][0];
        fr->dt_us = (uint32_t)r->steps[r->times[i]][1];
        clock += (int32_t)(r->steps[r->times[i]][1] + r->clock[i][0]);
        fr->has_rng = fr->has_clock = 1;
        fr->clock_us = clock;
        fr->rng_state = state;
        state = draw(state, r->draws[i][0]);
    }
    return 1;
}

/* The mission's file with the changes: where in the game's own, how many bytes
 * go, and which come */
static inline int write_changed(const char *game_dir, const recording *r, const char *path)
{
    static const char *const FORMS[] = {"%s/misn/%s.mis", "%s/misn/%s.MIS", "%s/MISN/%s.MIS",
                                        "%s/netmisn/%s.mis", "%s/netmisn/%s.MIS", "%s/NETMISN/%s.MIS"};
    const char *p = r->change;
    char *data = NULL;
    size_t size = 0u, at = 0u, i;
    FILE *f;
    int good = 1;
    for (i = 0u; data == NULL && i < sizeof FORMS / sizeof FORMS[0]; i++) {
        char name[1024];
        snprintf(name, sizeof name, FORMS[i], game_dir, r->mission);
        data = read_file(name, &size);
    }
    f = data != NULL ? fopen(path, "wb") : NULL;
    if (f == NULL) {
        free(data);
        return 0;
    }
    while (*p != '\0' && good) {
        char *end;
        const size_t where = strtoul(p, &end, 10);
        size_t count;
        if (*end != ':') break;
        count = strtoul(end + 1, &end, 10);
        good = *end == ':' && where >= at && where + count <= size;
        if (!good) break;
        good = fwrite(data + at, 1u, where - at, f) == where - at;
        at = where + count;
        for (p = end + 1; good && p[0] != ' ' && p[0] != '\0'; p += 2) {
            const char two[3] = {p[0], p[1], '\0'};
            good = p[1] != '\0' && fputc((int)strtoul(two, NULL, 16), f) != EOF;
        }
        while (*p == ' ') p++;
    }
    good = good && *p == '\0' && fwrite(data + at, 1u, size - at, f) == size - at;
    free(data);
    return fclose(f) == 0 && good;
}

/* Whether one of the texts, with commas between them, is in the name */
static inline int is_wanted(const char *name, const char *texts)
{
    while (texts != NULL && texts[0] != '\0') {
        const size_t n = strcspn(texts, ",");
        const char *p;
        for (p = name; n > 0u && p[0] != '\0'; p++)
            if (strncmp(p, texts, n) == 0) return 1;
        texts += n + (texts[n] == ',');
        if (texts[0] == '\0') return 0;
    }
    return 1;
}

#endif
