/* Level walk (hierarchy_walk_named 0x4DFCE4) and destructible structures
 * (0x42671C, 0x42649C, 0x4260E4, 0x425F2C, 0x426AFC, 0x426A04, 0x427FF8).
 *
 * The synthetic level's expected walk (order and world positions) was
 * computed by an independent Python transcription of src/hook/walk.c; the
 * real-level counts are what that walk finds in the GOG levels. */
#include "standalone/ow_dpc_walk.h"
#include "standalone/ow_formats.h"
#include "standalone/ow_game.h"
#include "standalone/ow_sim.h"
#include "standalone/ow_structures.h"

#include "../phase3/ow_test.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define K_BASE 0x00400000u
#define IMG_SIZE 0x400u

/* node offsets of the synthetic level */
#define N_ROOTS 0x20u
#define N_R0    0x40u
#define N_T     0x80u
#define N_FELL  0xC0u
#define N_FA3   0x100u
#define N_FA1   0x140u
#define N_R1    0x200u
#define N_RS    0x240u
#define N_1004  0x260u
#define N_R5    0x280u
#define N_100E  0x2C0u
#define N_G0    0x300u
#define N_G1    0x340u
#define N_GR    0x380u

static void w8(uint8_t *img, uint32_t o, uint32_t v) { img[o] = (uint8_t)v; }
static void w16(uint8_t *img, uint32_t o, uint32_t v)
{
    img[o] = (uint8_t)(v & 0xFFu);
    img[o + 1u] = (uint8_t)((v >> 8) & 0xFFu);
}
static void w32(uint8_t *img, uint32_t o, uint32_t v)
{
    w16(img, o, v & 0xFFFFu);
    w16(img, o + 2u, v >> 16);
}
static uint32_t ptr(uint32_t o) { return K_BASE + o; }
static uint16_t r16(const uint8_t *img, uint32_t o)
{
    return (uint16_t)((uint32_t)img[o] | ((uint32_t)img[o + 1u] << 8));
}

static void put_switch(uint8_t *img, uint32_t o, uint32_t id, uint32_t inst,
                       uint32_t c0, uint32_t c1)
{
    w8(img, o, 9u);
    w16(img, o + 2u, id);
    w16(img, o + 4u, inst);
    w8(img, o + 6u, 2u);
    w8(img, o + 7u, 0u);
    w32(img, o + 0x10u, ptr(c0));
    w32(img, o + 0x14u, ptr(c1));
}

/* Two roots. Root 0 is a group of [translate -> 0xFA1 switch, 0xFA5 switch,
 * 0xFA3 switch]; root 1 translates to [rotate (id 0x1010) -> 0x100E switch,
 * rescale to shift 3 -> 0x1004 switch]. Switch children are empty groups;
 * the 0xFA1 switch's first child has radius 777. */
static void build_level(uint8_t img[IMG_SIZE])
{
    static const int32_t rot_z90[9] = { 0, -4096, 0, 4096, 0, 0, 0, 0, 4096 };
    int k;
    memset(img, 0, IMG_SIZE);
    memcpy(img, "DCPM", 4u);
    w32(img, 4u, 0x43u);
    w32(img, 0xCu, K_BASE);
    w32(img, 0x10u, 5u);
    w32(img, 0x14u, ptr(N_ROOTS));
    w32(img, N_ROOTS, 2u);
    w32(img, N_ROOTS + 4u, ptr(N_R0));
    w32(img, N_ROOTS + 8u, ptr(N_R1));

    w8(img, N_R0, 1u);
    w32(img, N_R0 + 0x10u, 0x10000u);
    w8(img, N_R0 + 0x14u, 3u);
    w32(img, N_R0 + 0x18u, ptr(N_T));
    w32(img, N_R0 + 0x1Cu, ptr(N_FELL));
    w32(img, N_R0 + 0x20u, ptr(N_FA3));

    w8(img, N_T, 4u);
    w32(img, N_T + 4u, 1000u);
    w32(img, N_T + 8u, 2000u);
    w32(img, N_T + 0xCu, 3000u);
    w8(img, N_T + 0x12u, 1u);
    w32(img, N_T + 0x14u, ptr(N_FA1));

    put_switch(img, N_FELL, 0x0FA5u, 7u, N_G0, N_G1);
    put_switch(img, N_FA3, 0x0FA3u, 0u, N_G0, N_G1);
    put_switch(img, N_FA1, 0x0FA1u, 0u, N_GR, N_G1);

    w8(img, N_R1, 4u);
    w32(img, N_R1 + 4u, 400u);
    w32(img, N_R1 + 8u, 800u);
    w32(img, N_R1 + 0xCu, 1200u);
    w8(img, N_R1 + 0x12u, 2u);
    w32(img, N_R1 + 0x14u, ptr(N_R5));
    w32(img, N_R1 + 0x18u, ptr(N_RS));

    w8(img, N_RS, 12u);
    w16(img, N_RS + 4u, 3u);
    w16(img, N_RS + 6u, 1u);
    w32(img, N_RS + 8u, ptr(N_1004));
    put_switch(img, N_1004, 0x1004u, 0u, N_G0, N_G1);

    w8(img, N_R5, 5u);
    w16(img, N_R5 + 2u, 0x1010u);
    for (k = 0; k < 9; k++) w32(img, N_R5 + 4u + (uint32_t)k * 4u, (uint32_t)rot_z90[k]);
    w32(img, N_R5 + 0x28u, 10u);
    w32(img, N_R5 + 0x2Cu, 20u);
    w32(img, N_R5 + 0x30u, 30u);
    w8(img, N_R5 + 0x36u, 1u);
    w32(img, N_R5 + 0x38u, ptr(N_100E));
    put_switch(img, N_100E, 0x100Eu, 0u, N_G0, N_G1);

    w8(img, N_G0, 1u);
    w32(img, N_G0 + 0x10u, 0x100u);
    w8(img, N_G1, 1u);
    w32(img, N_G1 + 0x10u, 0x100u);
    w8(img, N_GR, 1u);
    w32(img, N_GR + 0x10u, 777u);
}

typedef struct walk_rec {
    int32_t  id;
    uint32_t node;
    int32_t  pos[3];
} walk_rec;

typedef struct walk_log {
    walk_rec rec[32];
    int      n;
} walk_log;

static void log_cb(void *user, int32_t id, uint32_t node_off, const int32_t wp[3],
                   uint32_t group_off)
{
    walk_log *l = (walk_log *)user;
    (void)group_off;
    if (l->n < 32) {
        l->rec[l->n].id = id;
        l->rec[l->n].node = node_off;
        memcpy(l->rec[l->n].pos, wp, sizeof(l->rec[l->n].pos));
        l->n++;
    }
}

static void test_walk_order_and_positions(void)
{
    /* children run last-first; the walk's identity is 4095 on the diagonal;
     * the rotate node's callback uses its own new matrix entry (it was
     * popped at its parent's index); the rescale shifts by the difference */
    static const walk_rec want[] = {
        { 0x0FA3, N_FA3,  { 0, 0, 0 } },
        { 0x0FA5, N_FELL, { 0, 0, 0 } },
        { 0x0FA1, N_FA1,  { 999, 1999, 2999 } },
        { 0x1004, N_1004, { 399, 799, 1199 } },
        { 0x1010, N_R5,   { 819, -410, 1229 } },
        { 0x100E, N_100E, { 409, 819, 1229 } },
    };
    static uint8_t img[IMG_SIZE];
    ow_dpc_scene *scene = (ow_dpc_scene *)calloc(1u, sizeof(ow_dpc_scene));
    walk_log log;
    size_t i;

    OW_ASSERT(scene != NULL);
    build_level(img);
    OW_ASSERT_EQ_INT(ow_dpc_parse(img, sizeof(img), NULL, scene), 0);
    memset(&log, 0, sizeof(log));
    OW_ASSERT_EQ_INT(ow_dpc_walk_level(scene, log_cb, &log), 2);
    OW_ASSERT_EQ_INT(log.n, (int)(sizeof(want) / sizeof(want[0])));
    for (i = 0u; i < sizeof(want) / sizeof(want[0]); i++) {
        OW_ASSERT_EQ_INT(log.rec[i].id, want[i].id);
        OW_ASSERT_EQ_U32(log.rec[i].node, want[i].node);
        OW_ASSERT_EQ_INT(log.rec[i].pos[0], want[i].pos[0]);
        OW_ASSERT_EQ_INT(log.rec[i].pos[1], want[i].pos[1]);
        OW_ASSERT_EQ_INT(log.rec[i].pos[2], want[i].pos[2]);
    }

    /* a child pointer outside the image is skipped, not read */
    w32(scene->raw_data, N_R0 + 0x1Cu, 0xFFFFFFF0u);
    memset(&log, 0, sizeof(log));
    OW_ASSERT_EQ_INT(ow_dpc_walk_level(scene, log_cb, &log), 2);
    OW_ASSERT_EQ_INT(log.n, 5);

    ow_dpc_free(scene);
    free(scene);
}

static void build_mission(ow_mis_mission *mis)
{
    memset(mis, 0, sizeof(*mis));
    snprintf(mis->title, sizeof(mis->title), "STRUCTS");
    mis->suit          = 2;
    mis->unit_count    = 1u;
    snprintf(mis->units[0].name, sizeof(mis->units[0].name), "Player");
    mis->units[0].type_id      = 100;
    mis->units[0].squad_size   = 1u;
    mis->units[0].flags        = 0x21u;
    mis->units[0].world_pos[0] = 399;
    mis->units[0].world_pos[1] = 799;
    mis->units[0].world_pos[2] = 3299;

    /* counter 0: 0x1004 destroyed; counter 1: 0x1004 attacked or worse;
     * counter 2: 0xFA1 damaged or worse */
    mis->counter_count = 3u;
    mis->trigger_count = 3u;
    mis->action_count  = 3u;
    mis->triggers[0].kind      = 2u;
    mis->triggers[0].params[0] = 0x1004;
    mis->triggers[0].params[2] = 3;
    mis->triggers[1].kind      = 2u;
    mis->triggers[1].params[0] = 0x1004;
    mis->triggers[1].params[2] = 1;
    mis->triggers[2].kind      = 2u;
    mis->triggers[2].params[0] = 0x0FA1;
    mis->triggers[2].params[2] = 2;
    {
        int t;
        for (t = 0; t < 3; t++) {
            mis->actions[t].trigger_index = t;
            mis->actions[t].kind          = 4u; /* counter t += 1 */
            mis->actions[t].params[0]     = t;
            mis->actions[t].params[1]     = 4;
            mis->actions[t].params[2]     = 1;
        }
    }

    /* pickups: hidden near the 0x1004 record, hidden far away, visible */
    mis->pickup_count = 3u;
    mis->pickups[0].item_id = 2600;
    mis->pickups[0].visible_range = 10;
    mis->pickups[0].world_pos[0] = 30000;
    mis->pickups[1].item_id = 2600;
    mis->pickups[1].visible_range = -10;
    mis->pickups[1].world_pos[0] = 500;
    mis->pickups[1].world_pos[1] = 800;
    mis->pickups[1].world_pos[2] = 2800;
    mis->pickups[2].item_id = 2600;
    mis->pickups[2].visible_range = -10;
    mis->pickups[2].world_pos[0] = 20000;
}

static void test_registration_damage_and_destruction(void)
{
    static uint8_t img[IMG_SIZE];
    ow_mis_mission *mis = (ow_mis_mission *)calloc(1u, sizeof(ow_mis_mission));
    ow_dpc_scene *scene = (ow_dpc_scene *)calloc(1u, sizeof(ow_dpc_scene));
    ow_sim *sim = (ow_sim *)calloc(1u, sizeof(ow_sim));
    const ow_structures *st;
    const uint8_t *raw;
    int32_t at[3] = { 0, 0, 0 };
    int32_t hp_before, armor_before;

    OW_ASSERT(mis != NULL && scene != NULL && sim != NULL);
    build_level(img);
    build_mission(mis);
    OW_ASSERT_EQ_INT(ow_dpc_parse(img, sizeof(img), NULL, scene), 0);
    ow_sim_init(sim);
    OW_ASSERT_EQ_INT(ow_sim_load(sim, "STRUCTS", mis, scene, NULL, 5u), 0);
    st = &sim->structures;
    raw = sim->dpc.raw_data;

    /* registration, in walk order; the record index replaces the u16 at +4 */
    OW_ASSERT_EQ_INT(st->count, 5);
    OW_ASSERT_EQ_INT(st->fell_count, 1);
    OW_ASSERT_EQ_U32(st->fell_nodes[0], N_FELL);
    OW_ASSERT_EQ_U32(r16(raw, N_FELL + 4u), 0u); /* was 7 */
    OW_ASSERT_EQ_U32(st->slots[0].node_off, N_FA3);
    OW_ASSERT_EQ_INT(st->slots[0].pos[0], 0x10440); /* 0xFA3: fixed position */
    OW_ASSERT_EQ_INT(st->slots[0].pos[1], 0x13880);
    OW_ASSERT_EQ_INT(st->slots[0].pos[2], 0x1100);
    OW_ASSERT_EQ_INT(st->slots[0].radius, 6400);
    OW_ASSERT_EQ_INT(st->slots[0].armor, 20);
    OW_ASSERT_EQ_U32(st->slots[1].node_off, N_FA1);
    OW_ASSERT_EQ_INT(st->slots[1].pos[0], 999);
    OW_ASSERT_EQ_INT(st->slots[1].radius, 777); /* first child's radius */
    OW_ASSERT_EQ_INT(st->slots[1].hp, 20);
    OW_ASSERT_EQ_INT(st->slots[1].sound_id, -1);
    OW_ASSERT_EQ_U32(r16(raw, N_FA1 + 4u), 1u);
    OW_ASSERT_EQ_U32(st->slots[2].node_off, N_1004);
    OW_ASSERT_EQ_INT(st->slots[2].pos[2], 1199 + 0x640); /* 0x1004: z + 0x640 */
    OW_ASSERT_EQ_INT(st->slots[2].max_hp, 25);
    OW_ASSERT_EQ_INT(st->slots[2].armor, 8);
    OW_ASSERT_EQ_U32(st->slots[3].node_off, N_R5);
    OW_ASSERT_EQ_U32(st->slots[4].node_off, N_100E);
    OW_ASSERT_EQ_INT(st->slots[4].sound_id, 0x83);
    OW_ASSERT_EQ_INT(ow_struct_find(sim, 0x1004u, 0), 2);
    OW_ASSERT_EQ_INT(ow_struct_find(sim, 0x1004u, 1), -1);
    OW_ASSERT_EQ_INT(sim->pickups[1].hidden, 1);
    OW_ASSERT_EQ_INT(sim->pickups[0].hidden, 0);

    /* armour 8 swallows 5: "attacked" (c=1) only */
    ow_struct_damage(sim, 2, 5);
    OW_ASSERT_EQ_INT(st->slots[2].hp, 25);
    OW_ASSERT_EQ_INT(sim->counters[1], 1);
    OW_ASSERT_EQ_INT(sim->counters[0], 0);
    /* 10 - 8: "damaged" (c=2), the switch still shows child 0 */
    ow_struct_damage(sim, 2, 10);
    OW_ASSERT_EQ_INT(st->slots[2].hp, 23);
    OW_ASSERT_EQ_INT(sim->counters[1], 2);
    OW_ASSERT_EQ_U32(raw[N_1004 + 7u], 0u);

    /* projectile hits: by id and record index; the 0xFA5 list by its index */
    ow_struct_projectile_hit(sim, 0x0FA1, 0, 3, at); /* record 0 is 0xFA3 */
    OW_ASSERT_EQ_INT(st->slots[1].hp, 20);
    ow_struct_projectile_hit(sim, 0x0FA1, 1, 3, at);
    OW_ASSERT_EQ_INT(st->slots[1].hp, 17);
    OW_ASSERT_EQ_INT(sim->counters[2], 1);
    ow_struct_projectile_hit(sim, 1, 0, 3, at);
    OW_ASSERT_EQ_U32(raw[N_FELL + 7u], 0u);
    ow_struct_projectile_hit(sim, 0x0FA5, 0, 3, at);
    OW_ASSERT_EQ_U32(raw[N_FELL + 7u], 1u);

    /* the rotate node's +6 byte is 0: its first damage only deactivates it */
    ow_struct_damage(sim, 3, 50);
    OW_ASSERT_EQ_INT(st->slots[3].active, 0);
    OW_ASSERT_EQ_INT(st->slots[3].hp, 20);

    /* destroying 0x1004: child n-1, then a blast of radius 5r/3 = 1066 and
     * max_hp + armour = 33 damage; it reaches the player and 0xFA1 (Chebyshev
     * 1200 - 777 <= 1066), whose own blast then misses the rest */
    sim->players[sim->local_player_slot].pos[0] = 399;
    sim->players[sim->local_player_slot].pos[1] = 799;
    sim->players[sim->local_player_slot].pos[2] = 3299;
    hp_before    = sim->players[sim->local_player_slot].hp;
    armor_before = sim->players[sim->local_player_slot].armor;
    ow_struct_damage(sim, 2, 100);
    OW_ASSERT_EQ_INT(st->slots[2].active, 0);
    OW_ASSERT_EQ_INT(st->slots[2].hp, 0);
    OW_ASSERT_EQ_U32(raw[N_1004 + 7u], 1u);
    OW_ASSERT_EQ_INT(sim->counters[0], 1);
    OW_ASSERT_EQ_INT(sim->counters[1], 3);
    OW_ASSERT_EQ_INT(st->slots[1].active, 0);
    OW_ASSERT_EQ_U32(raw[N_FA1 + 7u], 1u);
    OW_ASSERT_EQ_INT(sim->counters[2], 2);
    OW_ASSERT_EQ_INT(st->slots[4].active, 1);
    OW_ASSERT(sim->players[sim->local_player_slot].hp < hp_before ||
              sim->players[sim->local_player_slot].armor < armor_before);
    /* the hidden pickup within the radius is revealed, the far one is not */
    OW_ASSERT_EQ_INT(sim->pickups[1].hidden, 0);
    OW_ASSERT_EQ_INT(sim->pickups[2].hidden, 1);

    /* a splash only reaches live records: Chebyshev distance - radius <= r */
    ow_struct_splash(sim, st->slots[4].pos, 0, 0);
    OW_ASSERT_EQ_INT(st->slots[4].hp, 1);
    ow_struct_splash(sim, st->slots[4].pos, 10, 5);
    OW_ASSERT_EQ_INT(st->slots[4].active, 0);

    /* effect 1 (0x427FF8) destroys every record again and fells the list */
    ow_dpc_set_node_switch_state(&sim->dpc, N_FELL, 0u);
    ow_struct_destroy_all(sim);
    OW_ASSERT_EQ_INT(sim->counters[0], 2);
    OW_ASSERT_EQ_U32(raw[N_FELL + 7u], 1u);
    OW_ASSERT_EQ_U32(raw[N_FA3 + 7u], 1u);

    /* reset: the image as loaded, then the same registrations */
    ow_sim_reset(sim, 5u);
    raw = sim->dpc.raw_data;
    OW_ASSERT_EQ_INT(st->count, 5);
    OW_ASSERT_EQ_INT(st->fell_count, 1);
    OW_ASSERT_EQ_U32(raw[N_FELL + 7u], 0u);
    OW_ASSERT_EQ_U32(raw[N_1004 + 7u], 0u);
    OW_ASSERT_EQ_U32(r16(raw, N_FA1 + 4u), 1u);
    OW_ASSERT_EQ_INT(st->slots[2].hp, 25);
    OW_ASSERT_EQ_INT(st->slots[2].active, 1);
    OW_ASSERT_EQ_INT(sim->pickups[1].hidden, 1);

    ow_sim_destroy(sim);
    free(sim);
    free(scene);
    free(mis);
}

static void test_record_cap(void)
{
    static uint8_t img[IMG_SIZE];
    ow_mis_mission *mis = (ow_mis_mission *)calloc(1u, sizeof(ow_mis_mission));
    ow_dpc_scene *scene = (ow_dpc_scene *)calloc(1u, sizeof(ow_dpc_scene));
    ow_sim *sim = (ow_sim *)calloc(1u, sizeof(ow_sim));
    int32_t pos[3] = { 1, 2, 3 };
    int i;

    OW_ASSERT(mis != NULL && scene != NULL && sim != NULL);
    build_level(img);
    build_mission(mis);
    OW_ASSERT_EQ_INT(ow_dpc_parse(img, sizeof(img), NULL, scene), 0);
    ow_sim_init(sim);
    OW_ASSERT_EQ_INT(ow_sim_load(sim, "STRUCTS", mis, scene, NULL, 5u), 0);
    /* 55 records at most; the 56th registration changes nothing */
    for (i = sim->structures.count; i < OW_STRUCT_SLOTS; i++) {
        OW_ASSERT_EQ_INT(ow_struct_register(sim, N_G0, pos, 100, 5, 0, -1), 1);
    }
    OW_ASSERT_EQ_INT(sim->structures.count, OW_STRUCT_SLOTS);
    OW_ASSERT_EQ_INT(ow_struct_register(sim, N_FA1, pos, 100, 5, 0, -1), 0);
    OW_ASSERT_EQ_U32(r16(sim->dpc.raw_data, N_FA1 + 4u), 1u);

    ow_sim_destroy(sim);
    free(sim);
    free(scene);
    free(mis);
}

static void test_real_levels(void)
{
    static const struct {
        const char *mission;
        int32_t records, fell;
    } want[] = {
        { "Anub01", 50, 64 },  /* 50 x 0xFA1; one 0xFA5 node is reached twice */
        { "Anub02", 5, 270 },  /* 0xFA6 and four 0xFA2 */
        { "Rag01", 1, 0 },     /* the 0xFA3 tunnel */
        { "Dead04", 35, 0 },   /* 0x1014..0x1018 and 6 x 5 of 0x1019..0x101E */
    };
    const char *game_dir = getenv("OW_TEST_GAME_DIR");
    ow_game_config cfg;
    ow_game *game = NULL;
    size_t i;

    if (game_dir == NULL || game_dir[0] == '\0') {
        printf("SKIP test_real_levels (OW_TEST_GAME_DIR unset)\n");
        return;
    }
    ow_game_config_defaults(&cfg);
    cfg.game_dir      = game_dir;
    cfg.headless      = 1;
    cfg.offscreen     = 1;
    cfg.enable_audio  = 0;
    cfg.enable_input  = 0;
    cfg.renderer_name = "none";
    OW_ASSERT_EQ_INT(ow_game_create(&cfg, &game), 0);
    for (i = 0u; i < sizeof(want) / sizeof(want[0]); i++) {
        const ow_sim *sim;
        OW_ASSERT_EQ_INT(ow_game_load_mission(game, want[i].mission, NULL, 1u), 0);
        sim = ow_game_sim_const(game);
        printf("  %s: records %d, 0xFA5 list %d\n", want[i].mission,
               (int)sim->structures.count, (int)sim->structures.fell_count);
        OW_ASSERT_EQ_INT(sim->structures.count, want[i].records);
        OW_ASSERT_EQ_INT(sim->structures.fell_count, want[i].fell);
        if (i == 0u) {
            /* the record the Anub01 trace runs into at tick 302 */
            const ow_struct_slot *s = &sim->structures.slots[13];
            OW_ASSERT_EQ_INT(s->pos[0], -1030);
            OW_ASSERT_EQ_INT(s->pos[1], -9593);
            OW_ASSERT_EQ_INT(s->pos[2], 15996);
            OW_ASSERT_EQ_INT(s->radius, 600);
            OW_ASSERT_EQ_INT(s->max_hp, 20);
        }
        if (i == 2u) {
            OW_ASSERT_EQ_INT(sim->structures.slots[0].pos[0], 0x10440);
        }
    }
    ow_game_destroy(game);
}

int main(void)
{
    OW_RUN_TEST(test_walk_order_and_positions);
    OW_RUN_TEST(test_registration_damage_and_destruction);
    OW_RUN_TEST(test_record_cap);
    OW_RUN_TEST(test_real_levels);
    OW_TEST_FINISH("phase4_structures");
}
