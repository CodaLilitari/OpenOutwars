/* Synthetic inputs built here and in tools/emulate_picture_parts.py.
 * Compare the converted colours, the cloud and light pools, and the
 * lightning points and generator after each sweep. No game files. */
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

int main(void)
{
    OW_RUN_TEST(test_palette);
    OW_RUN_TEST(test_clouds);
    OW_RUN_TEST(test_bolts);
    OW_TEST_FINISH("phase4_picture_parts");
}
