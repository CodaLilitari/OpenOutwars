/* Synthetic inputs built here and in tools/emulate_picture_parts.py.
 * Compare the converted colours, the cloud and light pools, and the
 * lightning points and generator after each sweep. Check projected
 * faces before rasterization as well. No game files. */
#include "../phase3/ow_test.h"

#include "standalone/ow_sim.h"
#include "standalone/ow_textures.h"
#include "picture_parts_golden.h"

#define START 0x811C9DC5u

static uint32_t mix(uint32_t hash, int32_t value)
{
    hash = (hash ^ (uint32_t)value) * 0x01000193u;
    return hash ^ (hash >> 15);
}

static void put16(uint8_t *p, uint32_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}

/* One RGB555 palette shared by two tiny textures. The second one
 * asks for fog even when the first has the plain-colours flag. */
static void test_palette(void)
{
    static const float thick[3] = {0.75f, 1.25f, 2.5f};
    ow_textures t;
    uint8_t file[16 + 552 + 32] = {0};
    uint8_t *first = file + 16, *second = first + 552;
    int i, j;
    memcpy(file, "TCPMC", 5);
    file[12] = 2;
    put16(first, 548);
    first[4] = 0x10;
    first[8] = 1 | 8 | 0x10 | 0x20;
    put16(first + 12, 524);
    put16(first + 20, 256);
    first[22] = 1;
    for (i = 0; i < 256; i++) put16(first + 24 + i * 2, (uint32_t)i * 4051u & 0x7FFFu);
    first[536] = 16;
    first[544] = 1;
    first[546] = 2;
    second[0] = 28;
    second[4] = 0x10;
    second[8] = 1;
    second[16] = 16;
    second[24] = 1;
    second[26] = 2;
    ow_textures_begin(&t, 0x3259BCu, thick);
    OW_ASSERT_EQ_INT(ow_textures_add(&t, file, sizeof file), 0);
    OW_ASSERT_EQ_INT(t.count, 2);
    OW_ASSERT(t.pictures[0].plain == t.pictures[1].plain);
    OW_ASSERT(t.all[0].keyed && !t.all[1].keyed);
    OW_ASSERT(t.all[0].lit && t.all[1].lit);
    OW_ASSERT(t.pictures[0].dots == first + 548 && t.pictures[1].dots == second + 28);
    OW_ASSERT_EQ_SIZE(sizeof expected_palette / sizeof expected_palette[0], OW_TEXTURE_LISTS);
    for (i = 0; i < OW_TEXTURE_LISTS; i++) {
        uint32_t h = START;
        for (j = 0; j < 256; j++) h = mix(h, t.lists[0][256 * i + j]);
        if (h != expected_palette[i]) fprintf(stderr, "palette list %d\n", i);
        OW_ASSERT_EQ_U32(h, expected_palette[i]);
    }
    /* With both textures unfogged, every list uses the in-place
     * 555-to-565 conversion at 0x4D3E54. */
    second[8] |= 0x20;
    OW_ASSERT_EQ_INT(ow_textures_add(&t, file, sizeof file), 2);
    OW_ASSERT_EQ_INT(t.count, 4);
    OW_ASSERT(!t.all[2].lit && !t.all[3].lit);
    OW_ASSERT(t.pictures[2].plain == t.pictures[3].plain);
    for (j = 0; j < 256; j++) {
        const uint32_t c = (uint32_t)j * 4051u & 0x7FFFu;
        const uint16_t want = (uint16_t)((c & 31u) | (c & 0x7FE0u) << 1);
        OW_ASSERT_EQ_U32(t.lists[2][j], want);
        OW_ASSERT_EQ_U32(t.lists[2][31 * 256 + j], want);
    }
    OW_ASSERT_EQ_INT(ow_textures_add(&t, file, sizeof file - 1u), -1);
    OW_ASSERT_EQ_INT(t.count, 4);
    second[12] = 1; /* no palette of its own */
    OW_ASSERT_EQ_INT(ow_textures_add(&t, file, sizeof file), -1);
    OW_ASSERT_EQ_INT(t.count, 4);
    ow_textures_free(&t);
}

static uint32_t cloud_state(const ow_effects *fx)
{
    int i, k;
    uint32_t h = START;
    for (i = 0; i < OW_FX_CLOUDS; i++) {
        const ow_fx_cloud *c = &fx->clouds[i];
        if (!c->on) continue;
        h = mix(h, i);
        h = mix(h, c->kind);
        h = mix(h, c->size);
        h = mix(h, c->grows);
        h = mix(h, c->again);
        h = mix(h, c->waited);
        h = mix(h, c->picture);
        for (k = 0; k < 3; k++) h = mix(h, c->pos[k]);
        for (k = 0; k < 3; k++) h = mix(h, c->vel[k]);
        h = mix(h, c->lamp);
    }
    for (i = 0; i < OW_FX_LAMPS; i++) {
        const ow_fx_lamp *l = &fx->lamps[i];
        if (!l->on) continue;
        h = mix(h, i);
        h = mix(h, l->reach);
        h = mix(h, l->level);
    }
    return h;
}

static void test_clouds(void)
{
    static const int32_t pos[3] = {-501, 71, 7281}, ticks[] = {0, 1, 2, 3, 6, 4, 12, 7};
    ow_effects fx;
    ow_fx_album *a = &fx.albums[OW_FX_CLOUD];
    size_t i;
    ow_effects_open(&fx, NULL);
    a->count[OW_CLOUD_BLAST] = 9;
    a->count[OW_CLOUD_SMOKE] = 3;
    a->count[OW_CLOUD_FLAMES] = 2;
    a->count[OW_CLOUD_BUBBLES] = 3;
    OW_ASSERT(ow_fx_burst(&fx, pos, 760, OW_CLOUD_BLAST, 91) == &fx.clouds[0]);
    ow_fx_cloud_up(&fx, pos, -7, 375, OW_CLOUD_SMOKE);
    fx.clouds[1].grows = 3;
    OW_ASSERT(ow_fx_cloud_new(&fx, pos, 200, OW_CLOUD_FLAMES) == &fx.clouds[2]);
    OW_ASSERT(ow_fx_cloud_new(&fx, pos, 100, OW_CLOUD_BUBBLES) == &fx.clouds[3]);
    for (i = 0; i < sizeof expected_clouds / sizeof expected_clouds[0]; i++) {
        if (i == 18) OW_ASSERT(ow_fx_burst(&fx, pos, 335, OW_CLOUD_BLAST, 37) == &fx.clouds[0]);
        ow_fx_clouds_step(&fx, ticks[i % 8]);
        if (cloud_state(&fx) != expected_clouds[i]) fprintf(stderr, "cloud frame %u\n", (unsigned)i);
        OW_ASSERT_EQ_U32(cloud_state(&fx), expected_clouds[i]);
    }
}

static void test_bolts(void)
{
    static ow_sim sim;
    static const int16_t angles[3] = {0};
    static const int32_t from[3] = {333, -811, 102};
    int frame, i, j, k;
    ow_sim_init(&sim);
    sim.effects.albums[OW_FX_BOLT].count[0] = sim.effects.albums[OW_FX_BOLT].count[1] = 1;
    for (i = 0; i < 3; i++) {
        ow_sim_projectile *pr = &sim.projectiles[i];
        pr->weapon_id = i == 2 ? 35 : 34;
        pr->back = i == 1;
        memcpy(pr->left_at, from, sizeof from);
        ow_looks_begin(&sim, i, angles);
        OW_ASSERT(sim.looks.bolts[i].on);
    }
    sim.rng_state = 0x763519DBu;
    for (frame = 0; frame < (int)(sizeof expected_bolts / sizeof expected_bolts[0]); frame++) {
        int delta = frame * (frame - 17);
        uint32_t h;
        for (i = 0; i < 3; i++) {
            int32_t *p = sim.projectiles[i].pos;
            p[0] = from[0] + 37 * delta;
            p[1] = from[1] - delta;
            p[2] = from[2] - 7 * delta;
        }
        ow_looks_sweep(&sim);
        h = mix(START, (int32_t)sim.rng_state);
        for (i = 0; i < 3; i++) {
            const ow_look_bolt *b = &sim.looks.bolts[i];
            for (j = 0; j < OW_LOOKS_JOINTS; j++)
                for (k = 0; k < 3; k++) h = mix(h, b->points[j][k]);
            h = mix(h, b->phase);
        }
        if (h != expected_bolts[frame]) fprintf(stderr, "lightning frame %d\n", frame);
        OW_ASSERT_EQ_U32(h, expected_bolts[frame]);
    }
    ow_sim_destroy(&sim);
}

static void put32(uint8_t *p, uint32_t value)
{
    put16(p, value);
    put16(p + 2, value >> 16);
}

static uint32_t mix_float(uint32_t hash, float value)
{
    int32_t bits;
    memcpy(&bits, &value, sizeof bits);
    return mix(hash, bits);
}

/* Walk the sorted list in the original's bucket order. Mix the bits
 * of the stored floats so rounding differences are visible here. */
static uint32_t mesh_state(const ow_mesh_list *l)
{
    static const int planes[] = {OW_PLANE_U, OW_PLANE_V, OW_PLANE_NEAR};
    uint32_t i, h = START;
    for (i = 0; i < l->count; i++) {
        const uint32_t index = l->order[i];
        const ow_poly *p = &l->polys[index];
        const int textured = (p->flags & OW_POLY_TEXTURED) != 0u;
        int j, k;
        h = mix(h, l->depths[index]);
        h = mix(h, textured ? (int32_t)p->flags : p->colour);
        h = mix(h, p->count);
        h = mix(h, textured ? 0xA0 : 0xB0);
        if (textured) {
            h = mix(h, p->texture);
            h = mix_float(h, p->range);
            h = mix_float(h, p->nearest);
            h = mix_float(h, p->farthest);
            h = mix_float(h, p->from[0]);
            h = mix_float(h, p->from[1]);
            for (j = 0; j < 3; j++)
                for (k = 0; k < 3; k++) h = mix_float(h, p->plane[planes[k]][j]);
        }
        for (j = 0; j < p->count; j++) {
            h = mix(h, p->corners[j][0]);
            h = mix(h, p->corners[j][1]);
        }
    }
    return h;
}

static void test_meshes(void)
{
    static const int32_t depths[] = {87, 414, 753, 1181, 9834, 23995, 26012, 1300, 710, 21865, 103, 4055, 610, 21835,
                                     5016, 5017, 5018, 7516, 7517, 7518};
    static const int32_t turn[1][9] = {{4096, 0, 0, 0, 4096, 0, 0, 0, 4096}};
    static const int16_t points[4][3] = {{-790, -450, -17}, {681, -529, 82}, {731, 699, 143}, {-591, 438, 44}};
    static const uint16_t uv[] = {1, 0, 62, 0, 62, 63, 1, 63, 0x4000};
    static const ow_mesh_owner owner = {0};
    static uint8_t pixels[64 * 64];
    static uint16_t plain[256];
    uint8_t raw[512] = {0};
    ow_mesh_model model = {raw, sizeof raw, 0, 0};
    ow_mesh_seen seen = {&model, 0u, {70, -33, 0}, 5, 0, 0};
    ow_mesh_texture texture = {0};
    ow_mesh_frame frame = {0};
    ow_mesh_list list = {0};
    int i, j;
    size_t n;
    texture.keyed = 1;
    texture.picture.dots = pixels;
    texture.picture.width = texture.picture.height = 64;
    frame.textures = &texture;
    frame.texture_count = 1;
    frame.turns = turn;
    frame.owners = &owner;
    frame.centre[0] = 10752.0f;
    frame.centre[1] = 6976.0f;
    frame.scale[0] = 10239.5f;
    frame.scale[1] = 6463.5f;
    frame.waves[0] = 1313131 / 2441 * 100 / 20 % 4095;
    frame.waves[1] = 1313131 / 2441 * 100 / 29 % 4095;
    frame.end = 750.0f;
    frame.fog = 680.0f;
    frame.fog_colour = 0x345789u;
    put32(raw + 4, 64);
    put32(raw + 8, 4);
    put32(raw + 12, 96);
    put32(raw + 16, 3);
    for (i = 0; i < 4; i++)
        for (j = 0; j < 3; j++) put16(raw + 64 + 8 * i + 2 * j, (uint16_t)points[i][j]);
    /* A coloured triangle, a textured quad and a triangle facing away. */
    for (i = 0; i < 3; i++) {
        uint8_t *p = raw + 96 + 48 * i;
        p[0] = i == 1 ? 4 : 0;
        p[1] = 1;
        p[2] = 12;
        for (j = 0; j < 4; j++) put16(p + 4 + 2 * j, (uint32_t)j);
        put16(p + 16, (uint16_t)(i == 2 ? 4096 : -4096));
        p[18] = i == 1 ? 4 : 3;
        p[19] = 16;
        put32(p + 20, i == 1 ? 0x306u : 4u);
        put32(p + 24, 0x2062A514u);
        for (j = 0; j < 9; j++) put16(p + 28 + 2 * j, uv[j]);
    }
    OW_ASSERT_EQ_SIZE(sizeof expected_meshes / sizeof expected_meshes[0], sizeof depths / sizeof depths[0]);
    for (n = 0; n < sizeof depths / sizeof depths[0]; n++) {
        uint32_t h;
        if (n >= 14) {
            /* Try each side of 5000 and 7500, with and without fog. */
            seen.shift = 0;
            frame.reduction = n < 17 ? 2 : 1;
            frame.end = 9000.0f;
            frame.fog = 16000.0f;
            pixels[0x62] = 9;
            plain[9] = 0x75D4;
            texture.picture.plain = plain;
        }
        put16(raw + 2, n < 8 || n >= 14 ? 0 : n < 12 ? 0x1C84 : 0x1C89);
        seen.at[2] = depths[n];
        frame.foggy = (uint8_t)(n & 1u);
        list.count = 0;
        OW_ASSERT(ow_mesh_draw(&frame, &seen, &list));
        ow_mesh_order(&list);
        h = mesh_state(&list);
        OW_ASSERT_EQ_U32(h, expected_meshes[n]);
    }
    /* The plain triangle survives if a model is missing its texture.
     * The texture number is nine bits wide regardless of table size. */
    put16(raw + 2, 0);
    frame.reduction = 0;
    seen.shift = 5;
    seen.at[2] = 1181;
    frame.foggy = 0;
    list.count = 0;
    OW_ASSERT(ow_mesh_draw(&frame, &seen, &list));
    OW_ASSERT_EQ_U32(list.count, 2u);
    model.textures = 511;
    list.count = 0;
    OW_ASSERT(ow_mesh_draw(&frame, &seen, &list));
    OW_ASSERT_EQ_U32(list.count, 1u);
    OW_ASSERT_EQ_U32(list.polys[0].flags & OW_POLY_TEXTURED, 0u);
    model.textures = 0;
    frame.textures = NULL;
    frame.texture_count = 0;
    list.count = 0;
    OW_ASSERT(ow_mesh_draw(&frame, &seen, &list));
    OW_ASSERT_EQ_U32(list.count, 1u);
    ow_mesh_list_free(&list);
}

int main(void)
{
    OW_RUN_TEST(test_palette);
    OW_RUN_TEST(test_clouds);
    OW_RUN_TEST(test_bolts);
    OW_RUN_TEST(test_meshes);
    OW_TEST_FINISH("phase4_picture_parts");
}
