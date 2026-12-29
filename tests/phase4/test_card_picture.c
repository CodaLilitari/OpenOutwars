/* test_card_picture.c - Classic: Direct3D on the screen
 *
 * test_recordings compares the polygons of this mode with those that the
 * original gives to its card. Here they are drawn: once by the renderer, and
 * once by a card of a few lines that does what Direct3D says, one dot after the
 * other. Both pictures have to be the same but for rounding.
 *
 * That needs the game's files (OW_TEST_GAME_DIR) and OpenGL. OW_CARD_PICTURES
 * takes other missions than the five here, with commas between them, and with
 * OW_CARD_OUT=DIR both pictures are kept there. They are the game's art. */
#include "../phase3/ow_test.h"
#include "renderer/ow_renderer.h"
#include "renderer/ow_tex_cache.h"
#include "standalone/ow_classic.h"
#include "standalone/ow_game.h"

#include <math.h>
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

enum { WIDTH = OW_SCENE_WIDTH, ROWS = OW_SCENE_HEIGHT, DOWN = (OW_PANEL_HEIGHT - OW_SCENE_HEIGHT) / 2 };

typedef struct card {
    const ow_textures *textures;
    uint8_t *dots[OW_TEXTURES];
    float fog[3];
    float picture[ROWS][WIDTH][3];
} card;

static const uint8_t *card_dots(card *c, int32_t index)
{
    const ow_mesh_texture *x = &c->textures->all[index];
    if (c->dots[index] == NULL) {
        uint16_t colours[OW_TEXTURE_COLOURS];
        ow_p3_tex_desc desc;
        int i;
        for (i = 0; i < OW_TEXTURE_COLOURS; i++)
            colours[i] = (uint16_t)(c->textures->palettes[index][2 * i] | c->textures->palettes[index][2 * i + 1] << 8);
        memset(&desc, 0, sizeof desc);
        desc.palette = colours;
        desc.pixels = x->picture.dots;
        desc.width = (uint32_t)x->picture.width;
        desc.height = (uint32_t)x->picture.height;
        desc.see_through = OW_TEX_CARD;
        c->dots[index] = malloc((size_t)desc.width * desc.height * 4u);
        if (c->dots[index] != NULL) ow_tex_rgba(&desc, c->dots[index]);
    }
    return c->dots[index];
}

/* A texture that repeats, at the nearest dot or between four */
static void card_texel(card *c, int32_t index, float u, float v, float out[4])
{
    const ow_mesh_texture *x = &c->textures->all[index];
    const uint8_t *dots = card_dots(c, index);
    const int w = (int)x->picture.width, h = (int)x->picture.height;
    const float at[2] = {u * (float)w - (x->rough ? 0.0f : 0.5f), v * (float)h - (x->rough ? 0.0f : 0.5f)};
    const int left = (int)floorf(at[0]), top = (int)floorf(at[1]);
    const float part[2] = {x->rough ? 0.0f : at[0] - (float)left, x->rough ? 0.0f : at[1] - (float)top};
    int i, k;
    memset(out, 0, 4u * sizeof *out);
    for (i = 0; dots != NULL && i < 4; i++) {
        const int column = (((left + (i & 1)) % w) + w) % w, row = (((top + (i >> 1)) % h) + h) % h;
        const float share = (i & 1 ? part[0] : 1.0f - part[0]) * (i >> 1 ? part[1] : 1.0f - part[1]);
        for (k = 0; k < 4; k++) out[k] += share * (float)dots[4 * (row * w + column) + k] / 255.0f;
    }
}

/* What a dot becomes: the texture times the colour, then the fog, then what is under it */
static void card_dot(card *c, const ow_hard_poly *p, float *under, float u, float v, float clear)
{
    const uint32_t colour = p->corners[0].colour;
    float texel[4] = {1.0f, 1.0f, 1.0f, 1.0f}, alpha;
    int k;
    if (p->texture >= 0) card_texel(c, p->texture, u, v, texel);
    alpha = texel[3] * (float)(colour >> 24) / 255.0f;
    for (k = 0; k < 3; k++) {
        float value = texel[k] * (float)(colour >> (16 - 8 * k) & 255u) / 255.0f;
        if (p->foggy) value = value * clear + c->fog[k] * (1.0f - clear);
        under[k] = p->mode == OW_HARD_SOLID ? value
                 : p->mode == OW_HARD_DARKER ? under[k] * (1.0f - alpha)
                 : under[k] * (1.0f - alpha) + value * alpha;
    }
}

static float card_side(const ow_hard_corner *a, const ow_hard_corner *b, float x, float y)
{
    return (b->x - a->x) * (y - a->y) - (b->y - a->y) * (x - a->x);
}

/* A dot belongs to the triangle that its middle is in. That is at the whole
 * numbers. On an edge it does when the edge is a left one or a level top one. */
static int card_inside(const ow_hard_corner *a, const ow_hard_corner *b, float side)
{
    return side > 0.0f || (side == 0.0f && (b->y < a->y || (b->y == a->y && b->x > a->x)));
}

/* Cards count in parts of a dot. An edge that the clipping has left a
 * millionth of a dot within the picture begins at its first dot. */
static ow_hard_corner card_corner(const ow_hard_corner *from)
{
    ow_hard_corner c = *from;
    c.x = roundf(c.x * 256.0f) / 256.0f;
    c.y = roundf(c.y * 256.0f) / 256.0f;
    return c;
}

static void card_triangle(card *c, const ow_hard_poly *p, int second)
{
    const ow_hard_corner corners[3] = {card_corner(&p->corners[0]), card_corner(&p->corners[second]),
                                       card_corner(&p->corners[second + 1])};
    const ow_hard_corner *q[3] = {&corners[0], &corners[1], &corners[2]};
    const float all = card_side(q[0], q[1], q[2]->x, q[2]->y);
    float low[2], high[2];
    int x, y, i;
    if (all == 0.0f) return;
    if (all < 0.0f) {
        const ow_hard_corner *other = q[1];
        q[1] = q[2];
        q[2] = other;
    }
    low[0] = fminf(q[0]->x, fminf(q[1]->x, q[2]->x));
    low[1] = fminf(q[0]->y, fminf(q[1]->y, q[2]->y));
    high[0] = fmaxf(q[0]->x, fmaxf(q[1]->x, q[2]->x));
    high[1] = fmaxf(q[0]->y, fmaxf(q[1]->y, q[2]->y));
    for (y = (int)fmaxf(ceilf(low[1]), 0.0f); y <= (int)high[1] && y < ROWS; y++)
        for (x = (int)fmaxf(ceilf(low[0]), 0.0f); x <= (int)high[0] && x < WIDTH; x++) {
            float part[3], rhw = 0.0f, u = 0.0f, v = 0.0f, clear = 0.0f;
            int in = 1;
            for (i = 0; i < 3; i++) {
                const ow_hard_corner *a = q[(i + 1) % 3], *b = q[(i + 2) % 3];
                part[i] = card_side(a, b, (float)x, (float)y);
                in = in && card_inside(a, b, part[i]);
            }
            if (!in) continue;
            for (i = 0; i < 3; i++) {
                const float share = part[i] / fabsf(all) * q[i]->rhw;
                rhw += share;
                u += share * q[i]->uv[0];
                v += share * q[i]->uv[1];
                clear += share * (float)(q[i]->clear >> 24) / 255.0f;
            }
            card_dot(c, p, c->picture[y][x], u / rhw, v / rhw, clear / rhw);
        }
}

static void keep(const char *name, const char *kind, const uint8_t *rgba, uint32_t rows)
{
    const char *out = getenv("OW_CARD_OUT");
    char path[1024];
    if (out == NULL || out[0] == '\0') return;
    snprintf(path, sizeof path, "%s/%s_%s.png", out, name, kind);
    (void)ow_png_write_rgba(path, WIDTH, rows, rgba);
}

/* So many dots may be off. In the missions here fewer than 100 are, 360 more
 * when the edges of holes are cut out instead of mixed, and 1,000 without the
 * first row and column. Others have finer noise in their textures. */
static uint32_t may_be_off = 200u;

static void compare(const char *name, const card *c, const uint8_t *drawn)
{
    static uint8_t ours[ROWS * WIDTH * 4];
    uint32_t other = 0u;
    double sum = 0.0;
    int i, k;
    for (i = 0; i < ROWS * WIDTH; i++) {
        int most = 0;
        for (k = 0; k < 3; k++) {
            const int value = (int)lroundf(c->picture[i / WIDTH][i % WIDTH][k] * 255.0f);
            const int off = abs(value - drawn[4 * i + k]);
            ours[4 * i + k] = (uint8_t)value;
            sum += off;
            if (off > most) most = off;
        }
        ours[4 * i + 3] = 255u;
        if (most > 8) other++;
    }
    keep(name, "card", ours, ROWS);
    keep(name, "drawn", drawn, ROWS);
    printf("%s: %u of %d dots are more than 8 of 255 off, the mean is %.3f\n", name, (unsigned)other,
           ROWS * WIDTH, sum / (3.0 * ROWS * WIDTH));
    OW_ASSERT(other <= may_be_off);
    OW_ASSERT(sum / (3.0 * ROWS * WIDTH) < 0.6);
}

static ow_game *open_mission(const char *game_dir, const char *mission, int without_panel)
{
    ow_game_config cfg;
    ow_game *game = NULL;
    ow_game_config_defaults(&cfg);
    cfg.game_dir      = game_dir;
    cfg.renderer_name = "gl3";
    cfg.enable_audio  = 0;
    cfg.enable_input  = 0;
    cfg.headless      = 1;
    cfg.offscreen     = 1;
    cfg.hide_hud      = without_panel;
    cfg.visual_mode   = OW_VMODE_CLASSIC_D3D;
    if (ow_game_create(&cfg, &game) != 0 || ow_game_load_mission(game, mission, NULL, 1u) != 0) {
        ow_game_destroy(game);
        return NULL;
    }
    return game;
}

static uint8_t *capture(ow_game *game, uint32_t *polygons)
{
    char path[64];
    ow_capture_receipt receipt;
    uint8_t *drawn = NULL;
    uint32_t width = 0u, height = 0u;
    snprintf(path, sizeof path, "test_card_picture_%ld.png", own_number());
    if (ow_game_capture_frame(game, path, OW_VMODE_CLASSIC_D3D, 640, 480, &receipt) != 0) return NULL;
    (void)ow_png_read_rgba(path, &drawn, &width, &height);
    remove(path);
    *polygons = receipt.collected_faces;
    if (width == WIDTH && height == OW_PANEL_HEIGHT) return drawn;
    ow_tex_free(drawn);
    return NULL;
}

static void look(ow_game *game, const char *name)
{
    static card c;
    ow_p3_atmosphere air;
    const ow_classic *classic;
    uint32_t left, polygons = 0u;
    uint8_t *drawn = capture(game, &polygons);
    int i, k;

    OW_ASSERT(drawn != NULL);
    /* Black above and below it */
    for (i = 0; i < DOWN * WIDTH; i++) {
        const uint8_t *a = drawn + 4 * i, *b = drawn + 4 * ((DOWN + ROWS) * WIDTH + i);
        if (a[0] | a[1] | a[2] | b[0] | b[1] | b[2]) break;
    }
    OW_ASSERT_EQ_INT(i, DOWN * WIDTH);

    classic = ow_game_hard_view(game, ow_game_sim_const(game)->sim_time_us);
    OW_ASSERT(classic != NULL && classic->list.count > 0u);
    OW_ASSERT_EQ_U32(polygons, classic->list.count);
    memset(&c, 0, sizeof c);
    c.textures = &classic->textures;
    OW_ASSERT_EQ_INT(ow_game_get_last_render_stats(game, NULL, &air, NULL) >= 0, 1);
    for (k = 0; k < 3; k++) {
        c.fog[k] = (float)air.fog_rgb[k] / 255.0f;
        for (i = 0; i < ROWS * WIDTH; i++) c.picture[i / WIDTH][i % WIDTH][k] = (float)air.bg_rgb[k] / 255.0f;
    }
    for (left = classic->list.count; left > 0u; left--) {
        const ow_hard_poly *p = &classic->list.hard[classic->list.order[left - 1u]];
        for (i = 1; i + 1 < p->count; i++) card_triangle(&c, p, i);
    }
    compare(name, &c, drawn + 4 * DOWN * WIDTH);
    for (i = 0; i < OW_TEXTURES; i++) free(c.dots[i]);
    ow_tex_free(drawn);
}

/* With the panel the scene is at the top, and the cockpit of the software
 * renderer lies over it. Only the words are missing in that one. */
static void test_panel(void)
{
    const char *game_dir = getenv("OW_TEST_GAME_DIR");
    ow_game *game[2] = {open_mission(game_dir, "Rag01", 1), open_mission(game_dir, "Rag01", 0)};
    uint8_t *drawn[2] = {NULL, NULL};
    uint32_t polygons[2] = {0u, 0u}, open = 0u, covered = 0u, other[2] = {0u, 0u};
    const uint16_t *over;
    ow_classic *classic;
    int i, k;
    for (k = 0; k < 2; k++) {
        OW_ASSERT(game[k] != NULL);
        for (i = 0; i < 40; i++) (void)ow_game_step(game[k], 33u);
        drawn[k] = capture(game[k], &polygons[k]);
        OW_ASSERT(drawn[k] != NULL);
    }
    OW_ASSERT_EQ_U32(polygons[0], polygons[1]);
    classic = ow_game_hard_view(game[0], ow_game_sim_const(game[0])->sim_time_us);
    over = classic != NULL ? ow_classic_over(classic, ow_game_sim(game[0])) : NULL;
    OW_ASSERT(over != NULL);
    for (i = 0; i < WIDTH * OW_PANEL_HEIGHT; i++) {
        const uint8_t *is = drawn[1] + 4 * i;
        if (over[i] != 0u) {
            covered++;
            if ((is[0] >> 3 << 11 | is[1] >> 2 << 5 | is[2] >> 3) != over[i]) other[0]++;
        } else {
            open++;
            if (i >= ROWS * WIDTH || memcmp(is, drawn[0] + 4 * (DOWN * WIDTH + i), 3u) != 0) other[1]++;
        }
    }
    printf("%u of %u dots of the panel and %u of %u of the scene are words\n", (unsigned)other[0],
           (unsigned)covered, (unsigned)other[1], (unsigned)open);
    OW_ASSERT(covered > WIDTH * 76 && other[0] < covered / 20u);
    OW_ASSERT(open > ROWS * WIDTH / 2 && other[1] < open / 20u);
    for (k = 0; k < 2; k++) {
        ow_tex_free(drawn[k]);
        ow_game_destroy(game[k]);
    }
}

static void test_same_picture(void)
{
    const char *game_dir = getenv("OW_TEST_GAME_DIR"), *names = getenv("OW_CARD_PICTURES");
    if (names == NULL || names[0] == '\0') names = "Jug01,Rag01,OASIS1,oasis6,Mik01";
    else may_be_off = 800u;
    while (names[0] != '\0') {
        const size_t n = strcspn(names, ",");
        char mission[32];
        ow_game *game;
        int i;
        snprintf(mission, sizeof mission, "%.*s", (int)n, names);
        game = open_mission(game_dir, mission, 1);
        OW_ASSERT(game != NULL);
        for (i = 0; i < 40; i++) (void)ow_game_step(game, 33u);
        look(game, mission);
        ow_game_destroy(game);
        names += n + (names[n] == ',');
    }
}

int main(void)
{
    const char *game_dir = getenv("OW_TEST_GAME_DIR");
#if !defined(OW_STANDALONE_HAVE_RENDERER) || !OW_STANDALONE_HAVE_RENDERER
    game_dir = NULL;
#endif
    if (game_dir == NULL || game_dir[0] == '\0') {
        printf("test_card_picture: needs OW_TEST_GAME_DIR and a renderer\n");
        return 77;
    }
    OW_RUN_TEST(test_same_picture);
    OW_RUN_TEST(test_panel);
    OW_TEST_FINISH("test_card_picture");
}
