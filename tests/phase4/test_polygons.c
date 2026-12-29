/* Test the original software draw lists before rasterisation. A pickup
 * behind terrain can disappear without changing a single pixel.
 * Reproduce polygons_golden.h with tools/emulate_polygons.py. */
#include "renderer/ow_sha256.h"
#include "standalone/ow_classic.h"
#include "standalone/ow_game.h"
#include "standalone/ow_trace_replay.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct action {
    uint32_t tick, keys;
} action;

typedef struct picture {
    uint32_t update, water_us, count;
    const char *polygons, *pixels;
} picture;

typedef struct play {
    const char *mission;
    const action *keys;
    uint32_t seed, count, load, loaded, spawn;
    struct { uint32_t tick; int32_t us; } clock[3];
    const char *updates;
    picture frames[4];
} play;

#include "polygons_golden.h"

typedef struct watch {
    ow_classic *renderer;
    ow_sim *sim;
    const play *sample;
    ow_sha256_ctx updates;
    uint32_t next, tick, failures;
} watch;

static unsigned checked, polygons, updates;

/* Hash only the fields used by this packet kind. No padding, pointers,
 * unused planes or relative indices of textures. See polygon() in Python. */
static void word(ow_sha256_ctx *h, uint32_t n)
{
    uint8_t b[4] = {(uint8_t)n, (uint8_t)(n >> 8), (uint8_t)(n >> 16), (uint8_t)(n >> 24)};
    ow_sha256_update(h, b, sizeof b);
}

static void real(ow_sha256_ctx *h, float f)
{
    uint32_t bits;
    memcpy(&bits, &f, sizeof bits);
    word(h, bits);
}

static void colours(const uint16_t *pixels, size_t count, uint8_t digest[32])
{
    ow_sha256_ctx h;
    uint8_t row[512];
    ow_sha256_init(&h);
    while (count > 0) {
        size_t i, n = count < 256 ? count : 256;
        for (i = 0; i < n; i++) {
            row[2 * i] = (uint8_t)pixels[i];
            row[2 * i + 1] = (uint8_t)(pixels[i] >> 8);
        }
        ow_sha256_update(&h, row, 2 * n);
        pixels += n;
        count -= n;
    }
    ow_sha256_final(&h, digest);
}

static int draw_order(const ow_classic *c, char hex[OW_SHA256_HEX_SIZE])
{
    uint8_t known[OW_TEXTURES] = {0}, tx[OW_TEXTURES][64], digest[32];
    ow_sha256_ctx h;
    uint32_t i;
    ow_sha256_init(&h);
    for (i = 0; i < c->list.count; i++) {
        uint32_t k = c->list.order[i];
        const ow_poly *p;
        const ow_mesh_texture *x;
        int j, axis, t;
        if (k >= c->list.count) return 0;
        p = &c->list.polys[k];
        if ((uint32_t)p->count > OW_POLY_CORNERS) return 0;
        word(&h, c->list.depths[k]);
        word(&h, (uint32_t)p->count);
        for (j = 0; j < p->count; j++)
            for (axis = 0; axis < 2; axis++) word(&h, (uint32_t)p->corners[j][axis]);
        if (!(p->flags & OW_POLY_TEXTURED)) {
            word(&h, 0);
            word(&h, p->colour);
            continue;
        }
        word(&h, p->flags & 0xFFFFu);
        t = p->texture;
        if (t < 0 || t >= c->textures.count || t >= OW_TEXTURES) return 0;
        x = &c->textures.all[t];
        if (!known[t]) {
            const ow_tiles_texture *tex = &x->picture;
            if (!tex->dots || !tex->plain) return 0;
            ow_sha256_bytes(tex->dots, (size_t)tex->width * tex->height, tx[t]);
            colours(tex->plain - (x->lit ? 15 * 256 : 0), (x->lit ? 31u : 1u) * 256u, tx[t] + 32);
            known[t] = 1;
        }
        word(&h, x->picture.width);
        word(&h, x->picture.height);
        word(&h, x->keyed != 0);
        word(&h, x->lit != 0);
        ow_sha256_update(&h, tx[t], sizeof tx[t]);
        if (p->flags & OW_POLY_DEEP) {
            if (!(p->flags & OW_POLY_CLEAR)) real(&h, p->range);
            real(&h, p->nearest);
            real(&h, p->farthest);
            real(&h, p->from[0]);
            real(&h, p->from[1]);
            if (p->flags & OW_POLY_LAMP) word(&h, (uint32_t)p->lamp);
            for (j = 0; j < OW_PLANES; j++) {
                if (j >= OW_PLANE_X && j <= OW_PLANE_Z && !(p->flags & OW_POLY_LAMP)) continue;
                for (axis = 0; axis < 3; axis++) real(&h, p->plane[j][axis]);
            }
        } else {
            if (!(p->flags & OW_POLY_CLEAR)) word(&h, (uint32_t)p->level & 0x1F00u);
            for (j = 0; j < 3; j++)
                for (axis = 0; axis < 2; axis++) word(&h, (uint32_t)p->uv[j][axis]);
            for (j = 0; j < 3; j++)
                for (axis = 0; axis < 2; axis++) word(&h, (uint32_t)p->at[j][axis]);
        }
    }
    ow_sha256_final(&h, digest);
    ow_sha256_to_hex(digest, hex);
    return 1;
}

static void mismatch(watch *w, const char *what, const char *actual, const char *expected)
{
    fprintf(stderr, "%s %s%u after %u, %s: got %s, expected %s\n", w->sample->mission,
            w->sample->keys == fight ? "fight" : "wild", (unsigned)w->sample->seed,
            (unsigned)w->tick, what, actual, expected);
    w->failures++;
}

static void observe(void *user, const ow_trace_frame *fr)
{
    watch *w = user;
    const picture *ref;
    ow_trace_frame own = *fr;
    const uint16_t *pixels;
    uint8_t digest[32];
    char hex[OW_SHA256_HEX_SIZE], line[16384];
    size_t n;
    w->tick++;
    own.sounds[0] = own.sounds[1] = own.sounds[2] = NULL;
    n = ow_trace_format_frame(line, sizeof line, &own);
    if (n == 0 || fr->tick + 1u != w->tick) {
        mismatch(w, "trace", "missing", "one row per update");
        return;
    }
    ow_sha256_update(&w->updates, line, n);
    if (w->next >= 4u) return;
    ref = &w->sample->frames[w->next];
    if (ref->update != w->tick) return;
    w->next++;
    pixels = ow_classic_draw(w->renderer, w->sim, ref->water_us);
    if (!pixels) {
        mismatch(w, "software picture", "missing", ref->pixels);
        return;
    }
    if (!draw_order(w->renderer, hex)) {
        mismatch(w, "invalid polygon list", "unreadable", ref->polygons);
    } else if (w->renderer->list.count != ref->count || strcmp(hex, ref->polygons) != 0) {
        mismatch(w, "ordered polygons", hex, ref->polygons);
    }
    colours(pixels, OW_SCENE_WIDTH * OW_SCENE_HEIGHT, digest);
    ow_sha256_to_hex(digest, hex);
    if (strcmp(hex, ref->pixels) != 0) mismatch(w, "scene", hex, ref->pixels);
    checked++;
    polygons += w->renderer->list.count;
}

static int run(const char *dir, const play *p)
{
    ow_trace_file trace = {0};
    ow_trace_diff_opts opts;
    ow_trace_diff_report report = {0};
    ow_game_config cfg;
    ow_game *game = NULL;
    watch w = {0};
    const action *keys = p->keys;
    int32_t clock = 0;
    uint32_t i, change = 0u;
    uint8_t digest[32];
    char hex[OW_SHA256_HEX_SIZE];
    w.sample = p;
    w.renderer = ow_classic_new();
    ow_game_config_defaults(&cfg);
    cfg.game_dir = dir;
    cfg.offscreen = cfg.headless = 1;
    cfg.enable_audio = cfg.enable_input = 0;
    cfg.renderer_name = "none";
    trace.schema_version = OW_TRACE_SCHEMA_V1;
    trace.original_sim = 1;
    trace.tick_rate = 60u;
    trace.driver_id = 99;
    trace.seed = p->seed;
    snprintf(trace.mission, sizeof trace.mission, "%s", p->mission);
    trace.has_rng_at_load = trace.has_rng_after_load = 1;
    trace.rng_at_load = p->load;
    trace.rng_after_load = p->loaded;
    trace.frame_count = p->count;
    trace.frames = calloc(p->count, sizeof *trace.frames);
    if (!w.renderer || !trace.frames || ow_game_create(&cfg, &game) != 0 ||
        ow_game_load_mission(game, p->mission, NULL, p->seed) != 0) {
        mismatch(&w, "mission", "unavailable", "loaded");
        goto done;
    }
    w.sim = ow_game_sim(game);
    ow_classic_watch(w.renderer, w.sim);
    for (i = 0; i < p->count; i++) {
        ow_trace_frame *fr = &trace.frames[i];
        if (keys[1].tick == i) keys++;
        fr->actions = keys->keys;
        fr->tick = i;
        fr->dt_ticks = 2;
        fr->dt_us = i ? 32259u : 0u;
        clock += (int32_t)fr->dt_us;
        if (change < 3u && p->clock[change].tick == i) clock = p->clock[change++].us;
        fr->has_clock = 1;
        fr->clock_us = clock;
    }
    trace.frames[0].has_rng = 1;
    trace.frames[0].rng_state = p->spawn;
    ow_sha256_init(&w.updates);
    ow_trace_diff_opts_defaults(&opts);
    opts.continuous = 1;
    opts.frame = observe;
    opts.frame_user = &w;
    /* The fixture gives the runner inputs alone. Compare every T line
     * by the cumulative digest, including r, c, e, p and the camera. */
    if (ow_trace_replay_diff(w.sim, &trace, &opts, &report) != 0 ||
        report.load_rng != 1 || report.synchronized_ticks != 1u || w.tick != p->count ||
        (w.next < 4u && p->frames[w.next].update != 0u))
        mismatch(&w, "replay", "incomplete", "all updates and pictures, one spawn seed");
    ow_sha256_final(&w.updates, digest);
    ow_sha256_to_hex(digest, hex);
    if (strcmp(p->updates, hex) != 0) mismatch(&w, "updates", hex, p->updates);
    updates += w.tick;
    ow_classic_leave(w.renderer, w.sim);
done:
    ow_classic_free(w.renderer);
    ow_game_destroy(game);
    free(trace.frames);
    return w.failures != 0;
}

int main(void)
{
    const char *dir = getenv("OW_TEST_GAME_DIR");
    const char *only = getenv("OW_POLYGONS");
    const size_t count = sizeof SAMPLES / sizeof SAMPLES[0];
    size_t i;
    unsigned runs = 0u, bad = 0u;
    if (!dir || !*dir) {
        puts("SKIP phase4_polygons needs OW_TEST_GAME_DIR");
        return 77;
    }
    for (i = 0u; i < count; i++) {
        const play *p = &SAMPLES[i];
        if (only && *only && strcmp(p->mission, only) != 0) continue;
        if (p->count == 0 || p->frames[0].update == 0u) return 1;
        bad += (unsigned)run(dir, p);
        runs++;
    }
    printf("phase4_polygons: %u plays, %u updates, %u frames, %u polygons, %u failed\n",
           runs, updates, checked, polygons, bad);
    return !runs || bad || ((!only || !*only) && (runs != 54u || checked != 183u));
}
