/* test_recordings.c - missions of the original, played again
 *
 * The files in traces/emulated/ come from the original's own program, which
 * tools/emulate_game.py runs in an emulator. For each update they have the keys
 * and the time, how many random numbers there were until the next, how many of
 * those the picture took for what moves by itself, and 16 bits of a hash of what
 * the recorder would have written down: the player, what the script did, every
 * squad with its place, its hit points and its state, the state of the random
 * numbers, and from where the picture is seen. Every 30 updates have a hash of
 * what they and their pictures asked of the sounds and did with the music. Here
 * the engine plays the same missions, and each of its lines has to be the same,
 * and so has what its own picture draws and what is heard. For the fight and
 * wild recordings compare both the scene on its own and the full software
 * picture, including the panel and sights, before Windows draws text.
 *
 * With less detail the picture draws other things, takes other random numbers,
 * and so everything goes another way. The original has played the fight and wild
 * recordings at both lower levels too, from the same beginning and with the same
 * keys. For these there is one hash of all lines up to each picture
 * (picture_low_golden.h and picture_medium_golden.h, tools/emulate_picture.py).
 *
 * For Classic: Direct3D the original has played the fight and wild recordings
 * with a card that draws nothing. Its polygons, how the card was told to draw
 * them and the textures it was given are the same as here, for each picture
 * (direct3d_golden.h, tools/emulate_direct3d.py).
 *
 * That needs the game's files (OW_TEST_GAME_DIR). Without them only the files
 * themselves are looked at. OW_RECORDINGS=TEXT[,TEXT...] takes only those with
 * one of the texts in their name. Set OW_RECORDINGS_CONTINUOUS to seed only
 * the first update. When one fails, make the whole recording
 * again and let the tool say what is not the same:
 *   python3 tools/emulate_game.py again GAME_DIR traces/emulated/FILE.txt --only NAME --out DIR
 *   python3 tools/emulate_game.py compare GAME_DIR BUILD/openoutwars DIR/NAME.owtr
 * At a lower level of detail the first of these is
 *   python3 tools/emulate_picture.py GAME_DIR --pair --detail low --only NAME --out DIR
 * which also writes the pictures down. For the polygons of a card compare what
 * the first of these writes with what OW_POLYGONS_OUT=DIR leaves of this test:
 *   python3 tools/emulate_direct3d.py GAME_DIR --only NAME --out DIR */
#include "renderer/ow_renderer.h"
#include "renderer/ow_sha256.h"
#include "renderer/ow_tex_cache.h"
#include "standalone/ow_game.h"
#include "standalone/ow_classic.h"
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

enum { MOST = 3000, CHANGE = 4096, LINE = 16384, STEPS = 26, HEARD = 30 };

static const char *const FILES[] = {"aim", "arms", "fight", "lock", "long", "music", "near", "special", "wild"};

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

static char *read_file(const char *path, size_t *size)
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
static int take_values(const char *p, int width, int64_t *out, uint32_t *n)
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
static int take_times(const char *p, recording *r)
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

static int take_hashes(const char *p, uint16_t *out, uint32_t *n)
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
static char *next_recording(char *text, recording *r, int *good)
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

/* ---- the engine ----------------------------------------------------------- */

typedef struct picture_check {
    const char *name;
    uint32_t update, time_us;
    const char *sha256;
} picture_check;

static const picture_check PICTURES[] = {
#include "picture_golden.h"
};

static const picture_check COCKPITS[] = {
#include "cockpit_golden.h"
};

/* A picture at a lower level of detail, and the lines of all updates before it */
typedef struct lower_check {
    picture_check scene;
    const char *cockpit, *updates;
} lower_check;

static const lower_check LOW[] = {
#include "picture_low_golden.h"
};

static const lower_check MEDIUM[] = {
#include "picture_medium_golden.h"
};

/* What the original gives to its card for a picture: how many polygons, and
 * all of them in a text of one line for each */
typedef struct card_check {
    const char *name;
    uint32_t update, time_us, polygons, fog;
    const char *sha256;
} card_check;

static const card_check CARDS[] = {
#include "direct3d_golden.h"
};

/* Compare the RGB565 dots. They are little endian in GOG 1.0.
 * Use the time of its water animation, sampled separately from the
 * frame and mission clocks. Reading a second time must not step it. */
static void check_picture(ow_game *game, const picture_check *test, int cockpit)
{
    static uint8_t bytes[OW_SCENE_WIDTH * OW_PANEL_HEIGHT * 2];
    const size_t count = OW_SCENE_WIDTH * (cockpit ? OW_PANEL_HEIGHT : OW_SCENE_HEIGHT);
    const char *kind = cockpit ? "cockpit" : "scene";
    char actual[OW_SHA256_HEX_SIZE];
    const ow_sim *sim = ow_game_sim_const(game);
    const uint32_t seed = sim->rng_state;
    const uint16_t *view = ow_game_software_view(game, test->time_us, cockpit);
    size_t i;
    CHECK(view != NULL, "%s: no %s at %u", test->name, kind, (unsigned)test->update);
    if (!view) return;
    for (i = 0u; i < count; i++) {
        bytes[2u * i] = (uint8_t)view[i];
        bytes[2u * i + 1u] = (uint8_t)(view[i] >> 8);
    }
    ow_sha256_hex(bytes, 2u * count, actual);
    CHECK(strcmp(test->sha256, actual) == 0, "%s: %s after %u is %s, expected %s",
          test->name, kind, (unsigned)test->update, actual, test->sha256);
    if (test->update == 20u) {
        view = ow_game_software_view(game, test->time_us, cockpit);
        for (i = 0; view != NULL && i < count; i++)
            if (view[i] != (uint16_t)(bytes[2u * i] | bytes[2u * i + 1u] << 8)) break;
        CHECK(view != NULL && i == count, "%s: repeated %s draw differs", test->name, kind);
    }
    CHECK(sim->rng_state == seed, "%s: drawing changed the random numbers", test->name);
}

enum { NAME = 16 };

/* A texture by its size and its dots on the card, 1, 5, 5 and 5 bits each */
static void name_texture(const ow_textures *t, int32_t index, char name[NAME + 1])
{
    const ow_mesh_texture *x = &t->all[index];
    const size_t count = (size_t)x->picture.width * (size_t)x->picture.height;
    const uint16_t size[2] = {(uint16_t)x->picture.width, (uint16_t)x->picture.height};
    uint8_t head[4] = {(uint8_t)size[0], (uint8_t)(size[0] >> 8), (uint8_t)size[1], (uint8_t)(size[1] >> 8)};
    uint8_t digest[OW_SHA256_DIGEST_SIZE], *dots = malloc(4u * count + 1u);
    uint16_t colours[OW_TEXTURE_COLOURS];
    char hex[OW_SHA256_HEX_SIZE];
    ow_p3_tex_desc desc;
    ow_sha256_ctx sum;
    size_t i;
    memcpy(name, "?", 2u);
    if (dots == NULL) return;
    for (i = 0u; i < OW_TEXTURE_COLOURS; i++)
        colours[i] = (uint16_t)(t->palettes[index][2u * i] | t->palettes[index][2u * i + 1u] << 8);
    memset(&desc, 0, sizeof desc);
    desc.palette = colours;
    desc.pixels = x->picture.dots;
    desc.width = size[0];
    desc.height = size[1];
    desc.see_through = OW_TEX_CARD;
    ow_tex_rgba(&desc, dots);
    for (i = 0u; i < count; i++) {
        const uint8_t *d = dots + 4u * i;
        const uint32_t five[3] = {(d[0] * 31u + 254u) / 255u, (d[1] * 31u + 254u) / 255u, (d[2] * 31u + 254u) / 255u};
        const uint32_t dot = (d[3] ? 0x8000u : 0u) | five[0] << 10 | five[1] << 5 | five[2];
        dots[2u * i] = (uint8_t)dot;
        dots[2u * i + 1u] = (uint8_t)(dot >> 8);
    }
    ow_sha256_init(&sum);
    ow_sha256_update(&sum, head, sizeof head);
    ow_sha256_update(&sum, dots, 2u * count);
    ow_sha256_final(&sum, digest);
    ow_sha256_to_hex(digest, hex);
    memcpy(name, hex, NAME);
    name[NAME] = '\0';
    free(dots);
}

/* The same text as tools/emulate_direct3d.py */
static void check_card(ow_game *game, const card_check *test, char names[OW_TEXTURES][NAME + 1])
{
    const char *out = getenv("OW_POLYGONS_OUT");
    const ow_sim *sim = ow_game_sim_const(game);
    const uint32_t seed = sim->rng_state;
    const ow_classic *c = ow_game_hard_view(game, test->time_us);
    char line[64 + OW_POLY_CORNERS * 80], actual[OW_SHA256_HEX_SIZE], path[1024];
    uint8_t digest[OW_SHA256_DIGEST_SIZE];
    ow_sha256_ctx sum;
    uint32_t left;
    FILE *f = NULL;
    CHECK(c != NULL, "%s: no polygons at %u", test->name, (unsigned)test->update);
    if (c == NULL) return;
    if (out != NULL && out[0] != '\0') {
        snprintf(path, sizeof path, "%s/%s_%u.polygons", out, test->name, (unsigned)test->update);
        f = fopen(path, "wb");
        CHECK(f != NULL, "%s cannot be written", path);
    }
    CHECK(c->list.count == test->polygons, "%s: %u polygons after %u, not %u", test->name,
          (unsigned)c->list.count, (unsigned)test->update, (unsigned)test->polygons);
    ow_sha256_init(&sum);
    for (left = c->list.count; left > 0u; left--) {
        const ow_hard_poly *p = &c->list.hard[c->list.order[left - 1u]];
        const int with = p->texture >= 0;
        int n, i, k;
        if (with && names[p->texture][0] == '\0') name_texture(&c->textures, p->texture, names[p->texture]);
        n = snprintf(line, sizeof line, "%s %d %d %s", with ? names[p->texture] : "-", p->foggy ? 1 : 0,
                     !with ? 0 : c->textures.all[p->texture].rough ? 1 : 2,
                     p->mode == OW_HARD_SOLID ? "-" : p->mode == OW_HARD_DARKER ? "1:6" : "5:6");
        for (i = 0; i < p->count && i < OW_POLY_CORNERS; i++) {
            uint32_t words[8];
            memcpy(words, &p->corners[i], sizeof words);
            if (!p->foggy) words[5] = 0u;
            if (!with) words[6] = words[7] = 0u;
            for (k = 0; k < 8; k++)
                n += snprintf(line + n, sizeof line - (size_t)n, "%c%08x", k == 0 ? ' ' : ',', (unsigned)words[k]);
        }
        line[n++] = '\n';
        ow_sha256_update(&sum, line, (size_t)n);
        if (f != NULL) (void)fwrite(line, 1u, (size_t)n, f);
    }
    if (f != NULL) fclose(f);
    ow_sha256_final(&sum, digest);
    ow_sha256_to_hex(digest, actual);
    CHECK(strcmp(actual, test->sha256) == 0, "%s: a card gets other polygons after %u",
          test->name, (unsigned)test->update);
    CHECK(sim->rng_state == seed, "%s: drawing for a card changed the random numbers", test->name);
}

/* The cockpit that lies over a card's scene: where it has a dot, that is the
 * one of the whole software picture, and elsewhere the scene is to be seen. In
 * the first tile the software picture may have a piece of the panel's right
 * edge (ow_tiles_begin_panel), which a card does not have. */
static void check_over(ow_game *game, const card_check *test)
{
    enum { SCENE = OW_SCENE_WIDTH * OW_SCENE_HEIGHT, ALL = OW_SCENE_WIDTH * OW_PANEL_HEIGHT };
    static uint16_t scene[SCENE], whole[ALL];
    const uint16_t *view = ow_game_software_view(game, test->time_us, 0), *over;
    uint32_t i, wrong = 0u, open = 0u;
    ow_classic *c;
    if (view != NULL) memcpy(scene, view, sizeof scene);
    if (view != NULL && (view = ow_game_software_view(game, test->time_us, 1)) != NULL) memcpy(whole, view, sizeof whole);
    c = ow_game_hard_view(game, test->time_us);
    over = c != NULL ? ow_classic_over(c, ow_game_sim(game)) : NULL;
    CHECK(view != NULL && over != NULL && c->shown == over, "%s: no cockpit at %u", test->name, (unsigned)test->update);
    if (view == NULL || over == NULL) return;
    for (i = 0u; i < ALL; i++) {
        const uint16_t dot = over[i] == 0x0020u ? 0u : over[i]; /* what is black there */
        const int first = i / OW_SCENE_WIDTH < 8u && i % OW_SCENE_WIDTH < 8u;
        if (over[i] == 0u) open++;
        if (first ? over[i] != 0u : whole[i] != (over[i] != 0u ? dot : i < SCENE ? scene[i] : 1u)) wrong++;
    }
    CHECK(wrong == 0u && open > SCENE / 2u && open < SCENE, "%s: %u dots of the cockpit after %u are not the same, %u are open",
          test->name, (unsigned)wrong, (unsigned)test->update, (unsigned)open);
}

static size_t checked_scenes, checked_lower;

typedef struct watcher {
    ow_game *game;
    const picture_check *next;
    size_t remaining;
    const recording *r;
    uint32_t at, other, first;      /* updates so far, how many were not the same, and the first of them */
    uint32_t pictures, picture;     /* the same for the pictures after them */
    int32_t  moved;                 /* and what that one took */
    uint32_t sum, unheard, silent;  /* the same for the sounds: the hash so far, how many were not the same, the first */
    char     line[LINE], ours[LINE];
    char     textures[OW_TEXTURES][NAME + 1]; /* their names, as far as they are known */
} watcher;

static uint32_t fnv(uint32_t h, const char *text)
{
    for (; text != NULL && *text != '\0'; text++) h = (h ^ (uint8_t)*text) * 0x01000193u;
    return h;
}

static uint32_t draw(uint32_t state, int64_t count)
{
    while (count-- > 0) state = state * 0x41C64E6Du + 0x3039u;
    return state;
}

/* How many random numbers there are from one state to the other */
static int32_t draws_between(uint32_t from, uint32_t to)
{
    int32_t n = 0;
    for (; from != to && n < 10000; n++) from = draw(from, 1);
    return n;
}

static void watch(void *user, const ow_trace_frame *fr)
{
    watcher *w = (watcher *)user;
    ow_trace_frame own = *fr;
    uint32_t h = 0x811C9DC5u;
    size_t i, n;
    own.has_rng = own.has_clock = own.has_rng_end = own.has_rng_picture = own.has_view = 0;
    own.sounds[0] = own.sounds[1] = own.sounds[2] = NULL;
    n = ow_trace_format_frame(w->line, sizeof w->line - 96u, &own);
    if (n > 0u) n--;                /* the end of the line */
    n += (size_t)snprintf(w->line + n, 16u, " e=0x%x", (unsigned)fr->rng_end);
    if (w->at < w->r->count && w->r->moves[w->at][0] >= 0) /* there was a picture */
        n += (size_t)snprintf(w->line + n, 80u, " v=%d,%d,%d@%d,%d,%d", (int)fr->view[0], (int)fr->view[1],
                              (int)fr->view[2], (int)fr->eye[0], (int)fr->eye[1], (int)fr->eye[2]);
    for (i = 0u; i < n; i++) h = (h ^ (uint8_t)w->line[i]) * 0x01000193u;
    if (w->at >= w->r->count || (uint16_t)(h ^ h >> 16) != w->r->lines[w->at]) {
        if (w->other++ == 0u) {
            w->first = w->at;
            memcpy(w->ours, w->line, n + 1u);
        }
    }
    if (w->at < w->r->count && w->r->moves[w->at][0] >= 0) {
        const int32_t moved = draws_between(fr->rng_end, fr->rng_picture);
        if (moved != w->r->moves[w->at][0] && w->pictures++ == 0u) {
            w->picture = w->at;
            w->moved = moved;
        }
    }
    if (w->at % HEARD == 0u) w->sum = 0x811C9DC5u;
    snprintf(w->line, sizeof w->line, "%u ", (unsigned)w->at);
    w->sum = fnv(fnv(fnv(fnv(w->sum, w->line), fr->sounds[0]), " "), fr->sounds[1]);
    w->sum = fnv(fnv(fnv(w->sum, " "), fr->sounds[2]), "\n");
    w->at++;
    if (w->remaining != 0u && w->at == w->next->update) {
        check_picture(w->game, w->next, 0);
        check_card(w->game, &CARDS[w->next - PICTURES], w->textures);
        check_picture(w->game, &COCKPITS[w->next - PICTURES], 1);
        check_over(w->game, &CARDS[w->next - PICTURES]);
        w->next++;
        w->remaining--;
        checked_scenes++;
    } else if (w->remaining != 0u && w->at <= w->r->count && w->r->moves[w->at - 1u][0] >= 0) {
        /* The fixed panel persists between pictures. A span in the scene's
         * last tile may still affect a later sample at rows 404 to 407. */
        const ow_sim *sim = ow_game_sim_const(w->game);
        CHECK(ow_game_software_view(w->game, sim->sim_time_us, 1) != NULL,
              "%s: no intermediate picture at %u", w->r->name, (unsigned)w->at);
    }
    if ((w->at % HEARD == 0u || w->at == w->r->count) && w->r->heard_n > 0u &&
        (uint16_t)(w->sum ^ w->sum >> 16) != w->r->heard[(w->at - 1u) / HEARD] && w->unheard++ == 0u)
        w->silent = (w->at - 1u) / HEARD * HEARD;
}

typedef struct lower_watcher {
    ow_game *game;
    const lower_check *next;
    size_t remaining;
    uint32_t at;
    ow_sha256_ctx updates;
    char line[LINE];
} lower_watcher;

static void watch_lower(void *user, const ow_trace_frame *fr)
{
    lower_watcher *w = (lower_watcher *)user;
    const lower_check *test = w->next;
    ow_trace_frame own = *fr;
    size_t n;
    own.sounds[0] = own.sounds[1] = own.sounds[2] = NULL;
    n = ow_trace_format_frame(w->line, sizeof w->line, &own);
    ow_sha256_update(&w->updates, w->line, n);
    w->at++;
    if (w->remaining == 0u) return;
    if (w->at < test->scene.update) {
        (void)ow_game_software_view(w->game, ow_game_sim_const(w->game)->sim_time_us, 1); /* the panel stays */
    } else {
        picture_check cockpit = test->scene;
        ow_sha256_ctx so_far = w->updates;
        uint8_t digest[32];
        char hex[OW_SHA256_HEX_SIZE];
        cockpit.sha256 = test->cockpit;
        ow_sha256_final(&so_far, digest);
        ow_sha256_to_hex(digest, hex);
        CHECK(strcmp(hex, test->updates) == 0, "%s: the first %u updates are not the same",
              test->scene.name, (unsigned)w->at);
        check_picture(w->game, &test->scene, 0);
        check_picture(w->game, &cockpit, 1);
        w->next++;
        w->remaining--;
        checked_lower++;
    }
}

/* The mission's file with the changes: where in the game's own, how many bytes
 * go, and which come */
static int write_changed(const char *game_dir, const recording *r, const char *path)
{
    static const char *const FORMS[] = {"%s/misn/%s.mis", "%s/misn/%s.MIS", "%s/MISN/%s.MIS"};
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

/* The recording as a trace, and the game with its mission. file: a changed
 * one, or NULL. 0 when that cannot be done, and then there is nothing to free. */
static int begin(const char *game_dir, const recording *r, const char *file, int32_t detail,
                 ow_trace_file *trace, ow_game **game)
{
    ow_game_config cfg;
    uint32_t i, state = r->first;
    int32_t clock = 0;

    memset(trace, 0, sizeof *trace);
    snprintf(trace->mission, sizeof trace->mission, "%s", r->mission);
    trace->schema_version = OW_TRACE_SCHEMA_V1;
    trace->original_sim = 1;
    trace->tick_rate = 60u;
    trace->driver_id = r->driver;
    trace->has_rng_at_load = trace->has_rng_after_load = 1;
    trace->rng_at_load = r->at_load;
    trace->rng_after_load = r->after_load;
    trace->whole[0] = r->whole[0];
    trace->whole[1] = r->whole[1];
    trace->frame_count = r->count;
    trace->frames = calloc(r->count, sizeof *trace->frames);
    *game = NULL;
    ow_game_config_defaults(&cfg);
    cfg.game_dir      = game_dir;
    cfg.headless      = 1;
    cfg.offscreen     = 1;
    cfg.enable_audio  = 0;
    cfg.enable_input  = 0;
    cfg.renderer_name = "none";
    cfg.detail_level  = detail;
    if (trace->frames == NULL || ow_game_create(&cfg, game) != 0 ||
        ow_game_load_mission(*game, r->mission, file, 1u) != 0) {
        CHECK(0, "%s: the mission does not load", r->name);
        free(trace->frames);
        ow_game_destroy(*game);
        return 0;
    }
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

/* Its beginning with less detail, on the first random numbers alone */
static void play_lower(const char *game_dir, const recording *r, int32_t detail, const lower_check *tests, size_t count)
{
    static lower_watcher w;
    ow_game *game;
    ow_trace_file trace;
    ow_trace_diff_opts opts;
    ow_trace_diff_report rep;
    size_t i;
    memset(&w, 0, sizeof w);
    for (i = 0u; i < count; i++) {
        if (strcmp(tests[i].scene.name, r->name) != 0) continue;
        if (w.next == NULL) w.next = &tests[i];
        w.remaining++;
    }
    if (w.remaining == 0u || !begin(game_dir, r, NULL, detail, &trace, &game)) return;
    trace.frame_count = w.next[w.remaining - 1u].scene.update;
    w.game = game;
    ow_sha256_init(&w.updates);
    ow_trace_diff_opts_defaults(&opts);
    opts.continuous = 1;
    opts.frame = watch_lower;
    opts.frame_user = &w;
    CHECK(ow_trace_replay_diff(ow_game_sim(game), &trace, &opts, &rep) == 0 && w.remaining == 0u,
          "%s: no whole replay with less detail", r->name);
    free(trace.frames);
    ow_game_destroy(game);
}

static void play(const char *game_dir, const recording *r)
{
    static watcher w;
    char changed[64]; /* of this run alone, for several may go on in the same folder */
    ow_game *game;
    ow_trace_file trace;
    ow_trace_diff_opts opts;
    ow_trace_diff_report rep;
    uint32_t i, state = r->first;

    snprintf(changed, sizeof changed, "test_recordings_%ld.mis", own_number());
    if (r->change[0] != '\0' && !write_changed(game_dir, r, changed)) {
        CHECK(0, "%s: the mission's file cannot be changed", r->name);
        return;
    }
    if (!begin(game_dir, r, r->change[0] != '\0' ? changed : NULL, OW_DETAIL_HIGH, &trace, &game)) {
        if (r->change[0] != '\0') remove(changed);
        return;
    }
    for (i = 0u; i < r->count; i++) state = draw(state, r->draws[i][0]);
    memset(&w, 0, sizeof w);
    w.r = r;
    w.game = game;
    for (i = 0u; i < sizeof PICTURES / sizeof PICTURES[0]; i++) {
        if (strcmp(PICTURES[i].name, r->name) == 0) {
            if (w.next == NULL) w.next = &PICTURES[i];
            w.remaining++;
        }
    }
    ow_trace_diff_opts_defaults(&opts);
    opts.continuous = getenv("OW_RECORDINGS_CONTINUOUS") != NULL;
    opts.frame = watch;
    opts.frame_user = &w;
    CHECK(ow_trace_replay_diff(ow_game_sim(game), &trace, &opts, &rep) == 0, "%s: no replay", r->name);
    CHECK(w.remaining == 0u, "%s: did not check all scenes", r->name);
    CHECK(rep.load_rng == 1, "%s: another number of random numbers as it loads", r->name);
    CHECK(rep.frame_rng_alike + 1u == r->count && rep.frame_rng_compared == rep.frame_rng_alike,
          "%s: only %u matching frame boundaries", r->name, (unsigned)rep.frame_rng_alike);
    CHECK(rep.synchronized_ticks == (getenv("OW_RECORDINGS_CONTINUOUS") ? 1u : r->count),
          "%s: reset the stream %u times", r->name, (unsigned)rep.synchronized_ticks);
    /* The final draws entry stops at e=, with no following r=. */
    CHECK(ow_game_sim(game)->rng_updated == state, "%s: different last update state", r->name);
    CHECK(rep.draws_alike + 1u == r->count,
          "%s: %u of %u frames ended on the next update's random state, first difference after update %d",
          r->name, (unsigned)rep.draws_alike, (unsigned)r->count - 1u, (int)rep.draws_first_div);
    CHECK(w.other == 0u, "%s: %u of %u updates are not the same, the first here is\n%s", r->name,
          (unsigned)w.other, (unsigned)r->count, w.ours);
    CHECK(w.pictures == 0u, "%s: %u pictures take another number of random numbers, the first after update %u %d and not %d",
          r->name, (unsigned)w.pictures, (unsigned)w.picture, (int)w.moved, (int)r->moves[w.picture][0]);
    CHECK(w.unheard == 0u, "%s: something else is heard, %u times in 30 updates, the first of them after update %u",
          r->name, (unsigned)w.unheard, (unsigned)w.silent);
    free(trace.frames);
    ow_game_destroy(game);
    if (r->change[0] != '\0') remove(changed);
}

/* Whether one of the texts, with commas between them, is in the name */
static int is_wanted(const char *name, const char *texts)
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

int main(void)
{
    static recording r;
    const char *game_dir = getenv("OW_TEST_GAME_DIR"), *only = getenv("OW_RECORDINGS");
    unsigned played = 0u, updates = 0u;
    size_t f;
    CHECK(sizeof COCKPITS == sizeof PICTURES, "different numbers of scenes and cockpits");
    CHECK(sizeof CARDS / sizeof CARDS[0] == sizeof PICTURES / sizeof PICTURES[0],
          "different numbers of scenes in both ways");
    if (g_bad) return 1;
    for (f = 0u; f < sizeof PICTURES / sizeof PICTURES[0]; f++) {
        CHECK(strcmp(PICTURES[f].name, COCKPITS[f].name) == 0 &&
              PICTURES[f].update == COCKPITS[f].update && PICTURES[f].time_us == COCKPITS[f].time_us,
              "%s: different cockpit sample at %u", PICTURES[f].name, (unsigned)PICTURES[f].update);
        CHECK(strcmp(PICTURES[f].name, CARDS[f].name) == 0 &&
              PICTURES[f].update == CARDS[f].update && PICTURES[f].time_us == CARDS[f].time_us,
              "%s: different sample for a card at %u", PICTURES[f].name, (unsigned)PICTURES[f].update);
    }
    if (game_dir != NULL && game_dir[0] == '\0') game_dir = NULL;
    for (f = 0u; f < sizeof FILES / sizeof FILES[0]; f++) {
        char path[1024];
        char *text, *p;
        size_t size = 0u;
        int good = 1;
        snprintf(path, sizeof path, "%s/%s.txt", OW_TEST_RECORDINGS_DIR, FILES[f]);
        text = read_file(path, &size);
        CHECK(text != NULL, "%s is not there", path);
        if (text == NULL) continue;
        for (p = text; (p = next_recording(p, &r, &good)) != NULL;) {
            good = good && r.keys_n == r.count && r.times_n == r.count && r.clock_n == r.count &&
                   r.draws_n == r.count && r.moves_n == r.count && r.lines_n == r.count &&
                   r.heard_n == (r.count + HEARD - 1u) / HEARD;
            CHECK(good, "%s: %s makes no sense", path, r.name);
            if (!good) break;
            if (game_dir == NULL || !is_wanted(r.name, only)) continue;
            play(game_dir, &r);
            play_lower(game_dir, &r, OW_DETAIL_LOW, LOW, sizeof LOW / sizeof LOW[0]);
            play_lower(game_dir, &r, OW_DETAIL_MEDIUM, MEDIUM, sizeof MEDIUM / sizeof MEDIUM[0]);
            played++;
            updates += r.count;
        }
        free(text);
    }
    if (game_dir == NULL) printf("SKIP the missions themselves (OW_TEST_GAME_DIR unset)\n");
    if (game_dir != NULL && (!only || !*only)) {
        CHECK(checked_scenes == sizeof PICTURES / sizeof PICTURES[0], "some scenes have no recording");
        CHECK(checked_lower == (sizeof LOW + sizeof MEDIUM) / sizeof LOW[0], "some with less detail have none");
    }
    printf("recordings: %u missions, %u updates played, %u scene and cockpit pairs and %u with less detail, "
           "%d checks, %d failed\n",
           played, updates, (unsigned)checked_scenes, (unsigned)checked_lower, g_checks, g_bad);
    return g_bad != 0;
}
