/* test_anim.c - what moves by itself in a model (ow_anim.c): in scenes that are
 * put together at random, as in the original under emulation
 * (tools/emulate_anim.py), and in files that are broken. No game files. */
#include "../phase3/ow_test.h"

#include "anim_golden.h"
#include "standalone/ow_anim.h"
#include "standalone/ow_collide.h"
#include "standalone/ow_dpc_walk.h"

#include <stdlib.h>

enum { GROUP = 1, DETAIL = 2, MOVES = 3, SHIFT = 4, TURN = 5, SWITCH = 9, ZONE = 11, SCALE = 12 };
enum { ROOM = 0x20000, TELLERS = 4000, HEAD_OF_GROUP = 0x18 };
#define BASE 0x80010000u

/* ---- the scenes (tools/emulate_anim.py builds the same) ------------------- */

static uint32_t g_picks;

static int32_t pick(int32_t n)
{
    g_picks = g_picks * 0x41C64E6Du + 0x3039u;
    return (int32_t)(g_picks >> 16 & 0x7FFFu) % n;
}

static int32_t span(int32_t n) { return pick(2 * n + 1) - n; }

typedef struct file {
    uint8_t      raw[ROOM];
    uint32_t     used, root;
    uint32_t     told[TELLERS]; /* the nodes that show one of several things */
    int32_t      told_count;
    ow_dpc_scene scene;
    ow_anim_model model;
} file;

static void put16(uint8_t *p, int32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)((uint32_t)v >> 8);
}

static void put32(uint8_t *p, uint32_t v)
{
    put16(p, (int32_t)(v & 0xFFFFu));
    put16(p + 2, (int32_t)(v >> 16));
}

static void point(file *f, uint32_t at, uint32_t to) { put32(f->raw + at, BASE + to); }

static uint32_t node(file *f, uint32_t size)
{
    const uint32_t at = f->used;
    f->used += size;
    if (f->used > ROOM) abort();
    return at;
}

static void place(uint8_t *p, int32_t n)
{
    int k;
    for (k = 0; k < 3; k++) put32(p + 4 * k, (uint32_t)span(n));
}

static void matrix(uint8_t *p)
{
    int16_t angles[3];
    int32_t mat[9];
    int k;
    for (k = 0; k < 3; k++) angles[k] = (int16_t)(pick(4096) - 2048);
    ow_col_angles_to_matrix(angles, mat);
    for (k = 0; k < 9; k++) put32(p + 4 * k, (uint32_t)mat[k]);
}

static uint32_t volume(file *f)
{
    const uint32_t at = node(f, 0x64u);
    int half, k;
    f->raw[at] = (uint8_t)(3 + pick(4));
    for (half = 4; half <= 0x34; half += 0x30) {
        matrix(f->raw + at + half);
        for (k = 0; k < 3; k++) put32(f->raw + at + half + 0x24 + 4 * k, (uint32_t)(span(6000) + 2000));
    }
    return at;
}

static void fill_part(uint8_t *n, int32_t count)
{
    /* There and back (1) takes two pictures, and a start before the last. The
     * two at random divide by the number of pictures less one. */
    static const uint8_t always[16] = {1, 1, 2}; /* 1: whether it is seen or not */
    const int32_t mode = count > 1 ? pick(4) : 0;
    const int32_t first = mode == 1 ? 0 : pick(count);
    int k;
    n[5] = (uint8_t)pick(count);
    n[8] = (uint8_t)first;
    n[9] = (uint8_t)(mode == 1 ? count - 1 : first + pick(count - first));
    n[0x0A] = (uint8_t)mode;
    n[0x0B] = (uint8_t)count;
    n[0x0C] = (uint8_t)pick(count - (mode == 1));
    n[0x12] = always[pick(16)];
    n[0x13] = (uint8_t)pick(4);
    put16(n + 6, pick(4));
    for (k = 0x14; k <= 0x18; k += 4) {
        const int32_t low = pick(6);
        put16(n + k, low);
        put16(n + k + 2, low + pick(8));
    }
    if (pick(8) != 0) return;
    put16(n + 0x0E, 200 + pick(80)); /* one that has long waited, and will again */
    put16(n + 6, 256 + pick(40));
    put16(n + 0x14, 250 + pick(10));
    put16(n + 0x16, 260 + pick(300));
}

static void fill(file *f, int kind, uint32_t at, int32_t count, int32_t volumes)
{
    static const uint8_t flags[8] = {0, 0, 0, 0, 1, 8, 2, 4}, hidden[16] = {2, 1, 4};
    uint8_t *n = f->raw + at;
    if (kind == MOVES || kind == SWITCH) {
        if (f->told_count == TELLERS) abort();
        f->told[f->told_count++] = at;
    }
    switch (kind) {
    case GROUP:
        place(n + 4, 6000);
        put32(n + 0x10, (uint32_t)pick(9000));
        n[0x14] = (uint8_t)count;
        n[0x15] = flags[pick(8)];
        break;
    case DETAIL:
        place(n + 4, 3000);
        put32(n + 0x10, (uint32_t)count);
        break;
    case MOVES:
        fill_part(n, count);
        break;
    case SHIFT:
        place(n + 4, 8000);
        n[0x12] = (uint8_t)count;
        n[0x13] = hidden[pick(16)];
        break;
    case TURN:
        matrix(n + 4);
        place(n + 0x28, 8000);
        n[0x36] = (uint8_t)count;
        n[0x37] = hidden[pick(16)];
        break;
    case SWITCH:
        n[6] = (uint8_t)count;
        n[7] = (uint8_t)pick(count);
        n[8] = (uint8_t)pick(4);
        n[9] = (uint8_t)pick(count);
        break;
    case ZONE:
        n[4] = hidden[pick(16)];
        n[6] = (uint8_t)volumes;
        break;
    default:
        put16(n + 4, 3 + pick(4));
        put16(n + 6, count);
        break;
    }
}

static uint32_t grow(file *f, int depth)
{
    static const uint8_t KINDS[11] = {MOVES, MOVES, MOVES, GROUP, GROUP, DETAIL, SHIFT, TURN, SWITCH, ZONE, SCALE};
    static const uint8_t HEAD[13] = {0, 0x18, 0x14, 0x20, 0x14, 0x38, 0, 0, 0, 0x10, 0, 8, 8};
    const int kind = depth < 5 ? KINDS[pick(11)] : depth == 5 && pick(3) != 0 ? MOVES : 0;
    uint32_t kids[4], volumes[2], at, near = 0u;
    int32_t count, inside = 0, i;
    if (kind == 0) { /* nothing */
        at = node(f, HEAD[GROUP]);
        f->raw[at] = GROUP;
        f->raw[at + 0x15u] = 4u;
        return at;
    }
    count = kind == ZONE ? 2 : 1 + pick(4);
    for (i = 0; i < count; i++) kids[i] = i > 0 && pick(6) == 0 ? kids[i - 1] : grow(f, depth + 1);
    if (kind == ZONE)
        for (inside = 1 + pick(2), i = 0; i < inside; i++) volumes[i] = volume(f);
    at = node(f, HEAD[kind] + 4u * (uint32_t)(count + inside));
    f->raw[at] = (uint8_t)kind;
    for (i = 0; i < count; i++) {
        uint32_t to = kids[i];
        if (kind == DETAIL) { /* with how far away it is shown */
            to = node(f, 12u);
            put32(f->raw + to + 4u, near);
            near += (uint32_t)pick(32768) * 16u;
            put32(f->raw + to, near);
            point(f, to + 8u, kids[i]);
        }
        point(f, at + HEAD[kind] + 4u * (uint32_t)i, to);
    }
    for (i = 0; i < inside; i++) point(f, at + 0x10u + 4u * (uint32_t)i, volumes[i]);
    fill(f, kind, at, count, inside);
    return at;
}

/* Such a part would run off its pictures if a command put it on the first or the last. */
static int back_and_forth(const file *f, uint32_t at) { return f->raw[at] == MOVES && f->raw[at + 0x0Au] == 1u; }

static void make(file *f)
{
    int32_t i;
    memset(f, 0, sizeof *f);
    f->used = 0x20u;
    f->root = grow(f, 0);
    /* Some have a command for one that comes later in the file, so that none goes round. */
    for (i = 0; i + 1 < f->told_count; i++) {
        uint32_t to;
        if (pick(3) != 0) continue;
        to = f->told[i + 1 + pick(f->told_count - i - 1)];
        if (!back_and_forth(f, to)) point(f, f->told[i] + (f->raw[f->told[i]] == MOVES ? 0x1Cu : 0x0Cu), to);
    }
    f->scene.raw_data = f->raw;
    f->scene.raw_size = f->used;
    f->scene.raw_base = BASE;
    f->scene.root_offset = f->root;
    f->scene.root_shift = 5u;
}

/* ---- what they do --------------------------------------------------------- */

static uint32_t mixed(uint32_t h, uint32_t v)
{
    h = (h ^ v) * 0x01000193u;
    return h ^ h >> 15;
}

/* What each shows, and of what moves how long it waits, and its marks */
static uint32_t mix_state(uint32_t h, const file *f)
{
    int32_t i;
    for (i = 0; i < f->told_count; i++) {
        const uint8_t *n = f->model.raw + f->told[i];
        if (n[0] == SWITCH) {
            h = mixed(h, n[7]);
            continue;
        }
        h = mixed(mixed(h, n[0x0C]), n[0x0D]);
        h = mixed(mixed(h, (uint32_t)(n[0x0E] | n[0x0F] << 8)), (uint32_t)(n[6] | n[7] << 8));
        h = mixed(mixed(h, n[0x10]), n[0x11]);
    }
    return h;
}

/* Somewhere, and turned somehow */
static void stand(int32_t places, int32_t pos[3], int32_t mat[9])
{
    int16_t angles[3];
    int k;
    for (k = 0; k < 3; k++) pos[k] = span(places);
    for (k = 0; k < 3; k++) angles[k] = (int16_t)(pick(4096) - 2048);
    ow_col_angles_to_matrix(angles, mat);
}

/* Where the scene is from the eye, and the planes that bound the view */
static uint32_t mix_view(uint32_t h, const ow_anim_view *view)
{
    int k;
    for (k = 0; k < 3; k++) h = mixed(h, (uint32_t)view->at[k]);
    for (k = 0; k < 9; k++) h = mixed(h, (uint32_t)view->side[k]);
    for (k = 0; k < 9; k++) h = mixed(h, (uint32_t)view->height[k]);
    return h;
}

/* views: of the level, and of the two units */
static void frame(file files[2], ow_anim_clock *clock, ow_anim_view views[3])
{
    const int32_t ticks = 1 + pick(5), far = 100 + pick(400), level_far = 100 + pick(400);
    int32_t from[3], turned[9], pos[2][3], mat[2][9];
    int32_t i;
    stand(12000, from, turned);
    for (i = 0; i < 2; i++) stand(9000, pos[i], mat[i]);
    ow_anim_next_frame(clock, ticks);
    ow_anim_look(&views[0], from, turned, level_far, NULL);
    ow_anim_walk(&files[0].model, files[0].root, &views[0], clock);
    views[0].range = far;
    for (i = 1; i >= 0; i--) { /* the one that was made last comes first */
        ow_anim_look_at(&views[0], pos[i], mat[i], NULL, &views[1 + i]);
        ow_anim_walk(&files[1].model, files[1].root, &views[1 + i], clock);
    }
    for (i = 0; i < 2; i++) ow_anim_walk_restless(&files[i].model, clock);
    for (i = pick(3); i > 0; i--) {
        file *f = &files[pick(2)];
        uint32_t at, command;
        if (f->told_count == 0) continue;
        at = f->told[pick(f->told_count)];
        command = (uint32_t)pick(4);
        ow_anim_command(&f->model, at, command | (uint32_t)back_and_forth(f, at), clock);
    }
    if (pick(4) == 0) {
        file *f = &files[pick(2)];
        for (i = 0; i < 3; i++) from[i] = span(9000);
        ow_anim_walk_through(&f->model, f->root, from, clock, NULL);
    }
}

static void test_scenes(void)
{
    static file files[2];
    uint32_t s;
    int i;
    for (s = 0u; s < sizeof anim_golden / sizeof anim_golden[0]; s++) {
        ow_anim_clock clock;
        uint32_t seed, h = 0u;
        g_picks = s;
        for (i = 0; i < 2; i++) make(&files[i]);
        seed = (uint32_t)pick(32768);
        memset(&clock, 0, sizeof clock);
        clock.seed = &seed;
        (void)ow_anim_level_open(&files[0].model, &files[0].scene);
        if (!ow_anim_model_open(&files[1].model, &files[1].scene)) {
            files[1].model.scene = &files[1].scene; /* nothing in it moves, so there is no copy */
            files[1].model.raw = files[1].raw;
            files[1].model.level = &files[1].scene;
        }
        for (i = 0; i < ANIM_FRAMES; i++) {
            ow_anim_view views[3];
            int k;
            frame(files, &clock, views);
            h = mixed(mix_state(mix_state(mixed(0x811C9DC5u, h), &files[0]), &files[1]), seed);
            for (k = 0; k < 3; k++) h = mix_view(h, &views[k]);
        }
        if (h != anim_golden[s]) fprintf(stderr, "scene %u goes another way than in the original\n", (unsigned)s);
        OW_ASSERT_EQ_U32(h, anim_golden[s]);
        for (i = 0; i < 2; i++) ow_anim_model_close(&files[i].model);
    }
}

/* ---- one by one ----------------------------------------------------------- */

/* A part that shows one of so many things, each of them nothing */
static uint32_t moving(file *f, uint8_t mode, uint8_t count)
{
    const uint32_t nothing = node(f, HEAD_OF_GROUP), at = node(f, 0x20u + 4u * count);
    uint8_t i;
    f->raw[nothing] = GROUP;
    f->raw[at] = MOVES;
    f->raw[at + 9u] = (uint8_t)(count - 1u);
    f->raw[at + 0x0Au] = mode;
    f->raw[at + 0x0Bu] = count;
    for (i = 0u; i < count; i++) point(f, at + 0x20u + 4u * i, nothing);
    return at;
}

static uint32_t group(file *f, uint16_t id, uint32_t count, const uint32_t *children)
{
    const uint32_t at = node(f, HEAD_OF_GROUP + 4u * count);
    uint32_t i;
    f->raw[at] = GROUP;
    put16(f->raw + at + 2u, id);
    f->raw[at + 0x14u] = (uint8_t)count;
    for (i = 0u; i < count; i++) point(f, at + HEAD_OF_GROUP + 4u * i, children[i]);
    return at;
}

static uint32_t selector(file *f, uint16_t id, uint32_t count, const uint32_t *children)
{
    const uint32_t at = node(f, 0x10u + 4u * count);
    uint32_t i;
    f->raw[at] = SWITCH;
    put16(f->raw + at + 2u, id);
    f->raw[at + 6u] = (uint8_t)count;
    for (i = 0u; i < count; i++) point(f, at + 0x10u + 4u * i, children[i]);
    return at;
}

static void begin(file *f)
{
    memset(f, 0, sizeof *f);
    f->used = 0x20u;
}

static void end(file *f, uint32_t root)
{
    f->root = root;
    f->scene.raw_data = f->raw;
    f->scene.raw_size = f->used;
    f->scene.raw_base = BASE;
    f->scene.root_offset = root;
}

/* The switches of a suit go by how far their ids are after its own. */
static void test_the_switches_of_a_model(void)
{
    static file f;
    static const uint16_t ids[4] = {1001, 1009, 1010, 999};
    uint32_t children[6], parts[2], at[4], nothing, flame, i, seed = 1u;
    ow_anim_clock clock = {0};
    ow_anim_view view = {0};
    begin(&f);
    flame = moving(&f, 0u, 3u);
    nothing = group(&f, 0u, 0u, NULL);
    for (i = 0u; i < 4u; i++) {
        parts[0] = nothing;
        parts[1] = i == 0u ? flame : nothing;
        at[i] = children[i] = selector(&f, ids[i], 2u, parts);
    }
    children[4] = group(&f, 1002u, 0u, NULL); /* no switch, though it has the id of one */
    end(&f, group(&f, 1000u, 5u, children));
    OW_ASSERT(ow_anim_model_open(&f.model, &f.scene));
    OW_ASSERT_EQ_U32(f.model.parts[1], at[0]);
    OW_ASSERT_EQ_U32(f.model.parts[9], at[1]);
    OW_ASSERT_EQ_U32(f.model.parts[2], children[4]);
    OW_ASSERT_EQ_U32(f.model.parts[0], 0u); /* 1010 and 999 are nobody's */
    for (i = 3u; i < 9u; i++) OW_ASSERT_EQ_U32(f.model.parts[i], 0u);
    ow_anim_model_show(&f.model, 1, 1);
    ow_anim_model_show(&f.model, 9, 1);
    ow_anim_model_show(&f.model, 2, 1);
    ow_anim_model_show(&f.model, 3, 1);
    OW_ASSERT_EQ_INT(f.model.raw[at[0] + 7u], 1);
    OW_ASSERT_EQ_INT(f.model.raw[at[1] + 7u], 1);
    OW_ASSERT_EQ_INT(f.model.raw[at[2] + 7u], 0);
    OW_ASSERT_EQ_INT(f.model.raw[at[3] + 7u], 0);
    OW_ASSERT_EQ_INT(f.model.raw[children[4] + 7u], 0);
    OW_ASSERT_EQ_INT(f.raw[at[0] + 7u], 0); /* in the copy only */
    ow_anim_model_show(&f.model, 1, 2); /* it has no third one, */
    ow_anim_model_show(&f.model, 1, -1);
    OW_ASSERT_EQ_INT(f.model.raw[at[0] + 7u], 1);
    ow_anim_model_show(&f.model, 1, 0); /* but a first */
    OW_ASSERT_EQ_INT(f.model.raw[at[0] + 7u], 0);
    ow_anim_model_show(&f.model, 1, 1);

    clock.seed = &seed;
    view.all = 1;
    for (i = 0u; i < 5u; i++) {
        OW_ASSERT_EQ_INT(ow_anim_model_frame(&f.model, 1, 1), (int)i % 3);
        OW_ASSERT_EQ_INT(ow_anim_model_frame(&f.model, 1, 0), 0); /* that does not move, */
        OW_ASSERT_EQ_INT(ow_anim_model_frame(&f.model, 1, 2), 0); /* and that is not there */
        OW_ASSERT_EQ_INT(ow_anim_model_frame(&f.model, 1, -1), 0);
        OW_ASSERT_EQ_INT(ow_anim_model_frame(&f.model, 2, 0), 0);
        OW_ASSERT_EQ_INT(ow_anim_model_frame(&f.model, 3, 1), 0);
        ow_anim_next_frame(&clock, 1);
        ow_anim_walk(&f.model, f.root, &view, &clock);
    }
    ow_anim_model_close(&f.model);
}

/* A file can have several roots, and something in any of them that goes on
 * whether anybody sees it or not. */
static void test_other_roots(void)
{
    static file f;
    uint32_t part[3], list, k, root, seed = 1u;
    ow_anim_clock clock = {0};
    begin(&f);
    for (k = 0u; k < 3u; k++) {
        part[k] = moving(&f, 0u, 2u);
        f.raw[part[k] + 0x12u] = k < 2u;
    }
    root = group(&f, 1u, 1u, &part[0]);
    list = node(&f, 12u);
    put32(f.raw + list, 2u);
    point(&f, list + 4u, group(&f, 0u, 1u, &part[2]));
    point(&f, list + 8u, group(&f, 0u, 1u, &part[1]));
    point(&f, 0x14u, list);
    end(&f, root);
    OW_ASSERT(ow_anim_model_open(&f.model, &f.scene));
    OW_ASSERT_EQ_U32(f.model.restless_count, 2u);
    OW_ASSERT_EQ_U32(f.model.restless[0], part[0]);
    OW_ASSERT_EQ_U32(f.model.restless[1], part[1]);
    clock.seed = &seed;
    ow_anim_next_frame(&clock, 1);
    ow_anim_walk_restless(&f.model, &clock);
    for (k = 0u; k < 3u; k++) OW_ASSERT_EQ_INT(f.model.raw[part[k] + 0x0Cu], k < 2u);
    ow_anim_model_close(&f.model);
}

/* With one picture only there is nothing to choose, but the numbers are drawn. */
static void test_a_single_picture(void)
{
    static file f;
    int mode, i;
    for (mode = 0; mode < 6; mode++) {
        uint32_t part, seed = 7u, drawn = 7u;
        ow_anim_clock clock = {0};
        begin(&f);
        part = moving(&f, (uint8_t)mode, 1u);
        f.raw[part + 0x12u] = 1u;
        end(&f, part);
        OW_ASSERT(ow_anim_model_open(&f.model, &f.scene));
        clock.seed = &seed;
        ow_anim_next_frame(&clock, 1);
        ow_anim_walk_restless(&f.model, &clock);
        for (i = 0; i < (mode == 2 || mode == 3); i++) drawn = drawn * 0x41C64E6Du + 0x3039u;
        OW_ASSERT_EQ_U32(seed, drawn);
        /* there and back (1) runs off the one that it has, and there are no other kinds */
        OW_ASSERT_EQ_INT(f.model.raw[part + 0x0Cu], mode == 1);
        OW_ASSERT_EQ_INT(f.model.raw[part + 0x0Eu], mode == 3);
        ow_anim_model_close(&f.model);
    }
}

/* Two that command each other: the original would never come to an end. */
static void test_round_and_round(void)
{
    static file f;
    uint32_t two[2], nothing[3], part, k, seed = 1u;
    ow_anim_clock clock = {0};
    begin(&f);
    for (k = 0u; k < 3u; k++) nothing[k] = group(&f, 0u, 0u, NULL);
    for (k = 0u; k < 2u; k++) two[k] = selector(&f, 0u, 3u, nothing);
    for (k = 0u; k < 2u; k++) {
        f.raw[two[k] + 8u] = 2u; /* at its last picture: the last one there */
        f.raw[two[k] + 9u] = 2u;
        point(&f, two[k] + 0x0Cu, two[1u - k]);
    }
    part = moving(&f, 0u, 2u); /* and one that commands itself to go on */
    f.raw[part + 5u] = 1u;
    f.raw[part + 9u] = 1u;
    f.raw[part + 8u] = 1u;
    f.raw[part + 0x13u] = 1u;
    point(&f, part + 0x1Cu, part);
    nothing[0] = part;
    nothing[1] = two[0];
    end(&f, group(&f, 0u, 2u, nothing));
    OW_ASSERT(ow_anim_model_open(&f.model, &f.scene));
    clock.seed = &seed;
    ow_anim_command(&f.model, two[0], 2u, &clock);
    for (k = 0u; k < 2u; k++) OW_ASSERT_EQ_INT(f.model.raw[two[k] + 7u], 2);
    ow_anim_command(&f.model, part, 1u, &clock);
    OW_ASSERT_EQ_INT(f.model.raw[part + 0x0Cu], 1);
    ow_anim_model_close(&f.model);
}

/* ---- broken files --------------------------------------------------------- */

/* A copy of the file as long as it says, so that nothing behind it is read
 * unnoticed */
static ow_dpc_scene copied(const file *f, uint32_t size)
{
    ow_dpc_scene scene = f->scene;
    scene.raw_data = malloc(size);
    if (scene.raw_data == NULL) abort();
    memcpy(scene.raw_data, f->raw, size);
    scene.raw_size = size;
    return scene;
}

static void harm(file *f)
{
    int32_t i;
    for (i = 1 + pick(12); i > 0; i--) {
        const uint32_t at = 0x20u + (uint32_t)pick((int32_t)f->used - 0x20);
        switch (pick(4)) {
        case 0: /* any byte */
            f->raw[at] = (uint8_t)pick(256);
            break;
        case 1: /* a pointer to anywhere, before and behind the file too */
            put32(f->raw + (at & ~3u) - 4u, BASE - 0x100u + (uint32_t)pick(ROOM));
            break;
        case 2: /* another kind of node, or more children than there are */
            f->raw[at & ~3u] = (uint8_t)pick(16);
            break;
        default: /* one that shows something goes round, or tells itself */
            if (f->told_count > 0) {
                const uint32_t n = f->told[pick(f->told_count)];
                point(f, n + (f->raw[n] == MOVES ? 0x1Cu : 0x0Cu) + 4u * (uint32_t)pick(2),
                      f->told[pick(f->told_count)]);
            }
            break;
        }
    }
}

static void try_all(ow_anim_model *model, uint32_t size, ow_anim_clock *clock)
{
    int32_t from[3], turned[9];
    ow_anim_view view;
    ow_anim_pieces pieces;
    int i;
    for (i = 0; i < 12; i++) {
        stand(9000, from, turned);
        ow_anim_next_frame(clock, 1 + pick(5));
        ow_anim_look(&view, from, turned, 100 + pick(1000), NULL);
        view.all = pick(3) == 0;
        ow_anim_walk(model, model->scene != NULL ? model->scene->root_offset : 0u, &view, clock);
        ow_anim_walk(model, (uint32_t)pick(2) * size + (uint32_t)pick((int32_t)size), &view, clock);
        ow_anim_walk_through(model, (uint32_t)pick((int32_t)size + 8), from, clock, &pieces);
        OW_ASSERT(pieces.count >= 0 && pieces.count <= OW_ANIM_PIECES);
        ow_anim_walk_restless(model, clock);
        ow_anim_command(model, (uint32_t)pick((int32_t)size + 8), (uint32_t)pick(4), clock);
        ow_anim_zone(model, (uint32_t)pick((int32_t)size + 8), clock);
        ow_anim_model_show(model, i % OW_ANIM_PARTS, pick(6) - 1);
        OW_ASSERT(ow_anim_model_frame(model, i % OW_ANIM_PARTS, pick(6) - 1) < 256);
    }
}

static void test_broken_files(void)
{
    static file f;
    uint32_t s, seed;
    ow_anim_clock clock;
    for (s = 1000u; s < 3000u; s++) {
        ow_dpc_scene scene;
        ow_anim_model model;
        uint32_t size;
        g_picks = s;
        make(&f);
        if (pick(4) != 0) harm(&f);
        size = pick(3) == 0 ? 1u + (uint32_t)pick((int32_t)f.used) : f.used;
        scene = copied(&f, size);
        if (pick(8) == 0) scene.root_offset = (uint32_t)pick((int32_t)size + 8);
        seed = s;
        memset(&clock, 0, sizeof clock);
        clock.seed = &seed;
        (void)ow_anim_model_open(&model, &scene);
        OW_ASSERT(model.raw == NULL || model.raw != scene.raw_data);
        OW_ASSERT(model.restless_count <= OW_ANIM_RESTLESS);
        try_all(&model, size, &clock);
        ow_anim_model_close(&model);
        (void)ow_anim_level_open(&model, &scene);
        OW_ASSERT(model.raw == scene.raw_data);
        try_all(&model, size, &clock);
        ow_anim_model_close(&model);
        OW_ASSERT(model.raw == NULL && scene.raw_data != NULL);
        free(scene.raw_data);
    }
    OW_ASSERT(!ow_anim_model_open(&f.model, NULL) && f.model.raw == NULL);
    OW_ASSERT(!ow_anim_level_open(&f.model, NULL) && f.model.raw == NULL);
    try_all(&f.model, 0x20u, &clock);
}

/* Fifty groups one below the other, each with four ways to the next one: the
 * look has to end although it can not take them all. */
static void test_many_ways(void)
{
    static file f;
    uint32_t part, at, below, i, k, seed = 1u;
    ow_anim_clock clock = {0};
    ow_anim_view view = {0};
    memset(&f, 0, sizeof f);
    f.used = 0x20u;
    below = node(&f, 0x18u);
    f.raw[below] = GROUP;
    part = at = node(&f, 0x28u);
    f.raw[at] = MOVES;
    f.raw[at + 9u] = 1u;
    f.raw[at + 0x0Bu] = 2u;
    for (k = 0u; k < 2u; k++) point(&f, at + 0x20u + 4u * k, below);
    for (i = 0u; i < 50u; i++) {
        below = at;
        at = node(&f, 0x28u);
        f.raw[at] = GROUP;
        f.raw[at + 0x14u] = 4u;
        for (k = 0u; k < 4u; k++) point(&f, at + 0x18u + 4u * k, below);
    }
    f.scene.raw_data = f.raw;
    f.scene.raw_size = f.used;
    f.scene.raw_base = BASE;
    f.scene.root_offset = at;
    clock.seed = &seed;
    view.all = 1;
    OW_ASSERT(ow_anim_model_open(&f.model, &f.scene));
    ow_anim_next_frame(&clock, 1); /* in the very first one both marks are the same */
    for (i = 0u; i < 3u; i++) {
        ow_anim_next_frame(&clock, 1);
        ow_anim_walk(&f.model, at, &view, &clock);
        OW_ASSERT_EQ_INT(f.model.raw[part + 0x0Cu], (int)(i + 1u) % 2);
    }
    ow_anim_model_close(&f.model);
}

/* A mesh with so many polygons, seven words each and one more now and then */
static uint32_t mesh_of(file *f, uint32_t polygons)
{
    const uint32_t at = node(f, 0x2Cu);
    uint32_t i;
    put32(f->raw + at + 0x10u, polygons);
    point(f, at + 0x0Cu, f->used);
    for (i = 0u; i < polygons; i++) {
        const uint32_t words = 7u + i % 2u, poly = node(f, words * 4u);
        f->raw[poly + 2u] = (uint8_t)words;
        f->raw[poly + 0x15u] = 0xE0u | 0x15u; /* what else is in that byte stays */
    }
    return at;
}

/* Whether the polygons of a mesh are numbered from there on */
static int numbered(const file *f, const uint8_t *raw, uint32_t mesh, uint32_t from)
{
    uint32_t poly = mesh + 0x2Cu, left = f->raw[mesh + 0x10u];
    for (; left > 0u; left--, from++) {
        if (raw[poly + 0x15u] != ((from & 7u) << 5 | 0x15u)) return 0;
        poly += f->raw[poly + 2u] * 4u;
    }
    return 1;
}

/* A group shows one mesh, another one, and the first one again. The last comes
 * first, so the first one is numbered twice. */
static void test_the_numbers_of_polygons(void)
{
    static file f;
    static uint8_t copy[ROOM];
    uint32_t one, other, list, k;
    memset(&f, 0, sizeof f);
    f.used = 0x18u;
    one = mesh_of(&f, 5u);
    other = mesh_of(&f, 6u);
    f.root = node(&f, 0x18u + 3u * 4u);
    f.raw[f.root] = GROUP;
    f.raw[f.root + 0x14u] = 3u;
    for (k = 0u; k < 3u; k++) point(&f, f.root + 0x18u + 4u * k, k == 1u ? other : one);
    list = node(&f, 8u); /* one root */
    put32(f.raw + list, 1u);
    point(&f, list + 4u, f.root);
    point(&f, 0x14u, list);
    f.scene.raw_data = f.raw;
    f.scene.raw_size = f.used;
    f.scene.raw_base = BASE;
    f.scene.root_offset = f.root;
    memcpy(copy, f.raw, sizeof copy);
    OW_ASSERT_EQ_INT(ow_dpc_walk_numbers(&f.scene, copy, 6u), (6 + 5 + 6 + 5) % 8);
    OW_ASSERT(numbered(&f, copy, other, 6u + 5u));
    OW_ASSERT(numbered(&f, copy, one, 6u + 5u + 6u));
    OW_ASSERT(f.raw[one + 0x2Cu + 0x15u] == (0xE0u | 0x15u));
    /* A list that goes on beyond the file ends with it. */
    put32(f.raw + other + 0x10u, 0xFFFFFFFFu);
    (void)ow_dpc_walk_numbers(&f.scene, copy, 0u);
    OW_ASSERT_EQ_INT(ow_dpc_walk_numbers(NULL, copy, 3u), 3);
}

/* What breaks into pieces: its meshes, the last one first, and each where it
 * was. There is room for so many. */
static void test_the_pieces(void)
{
    static file f;
    static const int32_t pos[3] = {1000, -2000, 300};
    ow_anim_clock clock = {0};
    ow_anim_pieces pieces;
    uint32_t seed = 1u, one, other, moved, many;
    int i, k;
    memset(&f, 0, sizeof f);
    f.used = 0x20u;
    one = mesh_of(&f, 1u);
    other = mesh_of(&f, 1u);
    moved = node(&f, 0x14u + 4u);
    f.raw[moved] = SHIFT;
    f.raw[moved + 0x12u] = 1u;
    for (k = 0; k < 3; k++) put32(f.raw + moved + 4u + 4u * (uint32_t)k, (uint32_t)(10 * (k + 1)));
    point(&f, moved + 0x14u, other);
    many = node(&f, 0x18u + 40u * 4u);
    f.raw[many] = GROUP;
    f.raw[many + 0x14u] = 40u;
    for (i = 0; i < 40; i++) point(&f, many + 0x18u + 4u * (uint32_t)i, one);
    f.root = node(&f, 0x18u + 2u * 4u);
    f.raw[f.root] = GROUP;
    f.raw[f.root + 0x14u] = 2u;
    point(&f, f.root + 0x18u, one);
    point(&f, f.root + 0x1Cu, moved);
    f.scene.raw_data = f.raw;
    f.scene.raw_size = f.used;
    f.scene.raw_base = BASE;
    f.scene.root_offset = f.root;
    f.scene.root_shift = 5u;
    clock.seed = &seed;
    OW_ASSERT(ow_anim_model_open(&f.model, &f.scene));
    ow_anim_walk_through(&f.model, f.root, pos, &clock, &pieces);
    OW_ASSERT_EQ_INT(pieces.count, 2);
    OW_ASSERT(pieces.all[0].node == other && pieces.all[1].node == one && pieces.all[1].shift == 5);
    for (k = 0; k < 3; k++) { /* a matrix of no turn has 4095 in it and not 4096 */
        OW_ASSERT(abs(pieces.all[0].at[k] - pos[k] - 10 * (k + 1)) <= 2);
        OW_ASSERT(abs(pieces.all[1].at[k] - pos[k]) <= 2);
    }
    ow_anim_walk_through(&f.model, many, pos, &clock, &pieces);
    OW_ASSERT_EQ_INT(pieces.count, OW_ANIM_PIECES);
    ow_anim_walk_through(&f.model, f.used, pos, &clock, &pieces);
    OW_ASSERT_EQ_INT(pieces.count, 0);
    ow_anim_model_close(&f.model);
}

int main(void)
{
    OW_RUN_TEST(test_scenes);
    OW_RUN_TEST(test_the_switches_of_a_model);
    OW_RUN_TEST(test_other_roots);
    OW_RUN_TEST(test_a_single_picture);
    OW_RUN_TEST(test_round_and_round);
    OW_RUN_TEST(test_broken_files);
    OW_RUN_TEST(test_many_ways);
    OW_RUN_TEST(test_the_numbers_of_polygons);
    OW_RUN_TEST(test_the_pieces);
    OW_TEST_FINISH("anim");
}
