/* Numeric checks of the GOG 1.0 panel. No game files or display. */
#include "../phase3/ow_test.h"
#include "standalone/ow_sim.h"
#include "standalone/ow_combat.h"
#include "standalone/ow_panel.h"
#include "standalone/ow_target_lock.h"

static ow_sim sim;
static const int32_t EVEN[9] = {4096, 0, 0, 0, 4096, 0, 0, 0, 4096};

static ow_panel *fresh(void)
{
    ow_panel *p = &sim.picture.panel;
    memset(&sim, 0, sizeof sim);
    ow_panel_reset(p);
    memset(p->at, 0, sizeof p->at);
    sim.player.max_hp = 50;
    sim.player.max_armor = 40;
    sim.rng_state = 1u;
    return p;
}

static uint32_t after(unsigned n)
{
    uint32_t seed = 1u;
    while (n-- > 0u) seed = seed * 0x41C64E6Du + 0x3039u;
    return seed;
}

static void test_bars_and_centre(void)
{
    ow_panel *p = fresh();
    sim.player.hp = -1;
    sim.player.armor = 80;
    sim.player.combat.suit_class = OW_SUIT_INFANTRY;
    ow_panel_finish(&sim, EVEN);
    OW_ASSERT_EQ_INT(p->bars[0].value, 0);
    OW_ASSERT_EQ_INT(p->bars[1].value, 40);
    OW_ASSERT_EQ_INT(p->bars[2].maximum, 50);
    OW_ASSERT_EQ_INT(p->bars[3].value, 0);
    OW_ASSERT_EQ_INT(p->bars[4].maximum, 0);
    OW_ASSERT_EQ_INT(p->shape_count, 1);
    OW_ASSERT_EQ_INT(p->shapes[0].kind, 4);
    OW_ASSERT_EQ_INT(p->shapes[0].x, 70);
    OW_ASSERT_EQ_INT(p->shapes[0].y, 425);
    OW_ASSERT_EQ_U32(sim.rng_state, after(4 + 3));
    ow_panel_begin(p);
    sim.player.combat.suit_class = OW_SUIT_SCOUT;
    sim.player.jet_fuel = 50;
    ow_panel_finish(&sim, EVEN);
    OW_ASSERT_EQ_INT(p->bars[4].value, 50);
    OW_ASSERT_EQ_U32(sim.rng_state, after(7 + 5 + 3));
}

static void test_route_time_and_clip(void)
{
    ow_panel *p = fresh();
    sim.player_area_count = 1u;
    sim.mission.nav_count = 1u;
    sim.mission.nav_points[0].world_pos[1] = 9000;
    sim.last_dt_ms = 33u;
    sim.mission_timer.accum_us = 499999u;
    ow_panel_route(&sim);
    ow_panel_finish(&sim, EVEN);
    OW_ASSERT_EQ_INT(p->brackets, 1);
    OW_ASSERT_EQ_INT(p->shapes[0].x, 320);
    OW_ASSERT_EQ_INT(p->shapes[0].y, 202);
    OW_ASSERT_EQ_INT(p->shapes[0].rgb[0], 0);
    OW_ASSERT_EQ_INT(p->shapes[1].kind, 6);
    OW_ASSERT_EQ_INT(p->shapes[1].y, 400);
    OW_ASSERT_EQ_U32(sim.rng_state, after(4 + 3 * 3));
    ow_panel_begin(p);
    ow_panel_route(&sim);
    sim.mission_timer.accum_us = 500000u;
    ow_panel_finish(&sim, EVEN);
    OW_ASSERT_EQ_INT(p->shapes[0].rgb[0], 255);
    ow_panel_begin(p);
    sim.player_area_done[0] = 1;
    ow_panel_route(&sim);
    ow_panel_finish(&sim, EVEN);
    OW_ASSERT_EQ_INT(p->shape_count, 1);
}

static void test_grab_and_sensors(void)
{
    ow_panel *p = fresh();
    const int32_t pos[3] = {4096, 0, 0};
    sim.player.combat.body.angles[2] = 1024;
    sim.player.combat.body.carried = 1;
    sim.mission.atmo_raw.sensor_degradation = 50;
    ow_panel_actor(&sim, pos, 200, 1);
    OW_ASSERT_EQ_INT(p->count, 0);
    ow_panel_actor(&sim, pos, 300, 1);
    ow_panel_trail(&sim, 300);
    ow_panel_finish(&sim, EVEN);
    OW_ASSERT_EQ_INT(p->sweep, 0);
    OW_ASSERT_EQ_INT(p->trail[3], 150);
    OW_ASSERT_EQ_INT(p->shape_count, 2);
    OW_ASSERT_EQ_INT(p->shapes[0].kind, 2);
    OW_ASSERT_EQ_INT(p->shapes[0].x, 85);
    OW_ASSERT_EQ_INT(p->shapes[0].y, 425);
    OW_ASSERT_EQ_INT(p->shapes[0].rgb[0], 248);
}

/* Lose sight of a manually selected actor between the two lock passes.
 * The first pass has already offered him to the panel. */
static int visible_once(void *user, const int32_t from[3], const int32_t to[3], ow_lock_ray whose)
{
    const ow_panel *p = user;
    (void)from;
    (void)to;
    (void)whose;
    return p->count == 0;
}

static void mark(void *user, const int32_t pos[3])
{
    ow_panel_target(user, pos);
}

static void test_lock_passes(void)
{
    ow_panel *p = fresh();
    const ow_lock_actor actor = {1, 0, 0, 0, 100, {0, 1200, 0}};
    const ow_lock_view view = {EVEN, p->at, 100, 0, visible_once, p, mark};
    const ow_lock_keys keys = {1, 0, 0};
    ow_lock lock = {0, 1};
    int32_t sounds[OW_LOCK_SOUNDS];
    OW_ASSERT_EQ_INT(ow_lock_step(&lock, &view, &actor, 1, &keys, sounds), 1);
    OW_ASSERT_EQ_INT(p->count, 1);
    OW_ASSERT_EQ_INT(p->markers[0].pos[1], 1200);
    OW_ASSERT_EQ_INT(lock.actor, -1);
    OW_ASSERT_EQ_INT(sounds[0], OW_LOCK_SOUND_LOST);
}

static void test_full_scope(void)
{
    ow_panel *p = fresh();
    int32_t pos[3] = {0, 0, 0};
    int i;
    for (i = 0; i < OW_PANEL_MARKERS; i++) {
        pos[1] += 32;
        ow_panel_actor(&sim, pos, 300, 0);
    }
    OW_ASSERT_EQ_INT(p->count, OW_PANEL_MARKERS);
    OW_ASSERT_EQ_INT(p->farthest, OW_PANEL_MARKERS - 1);
    pos[1] = 1600;
    ow_panel_actor(&sim, pos, 300, 1);
    OW_ASSERT_EQ_INT(p->markers[p->farthest].friendly, 1);
    ow_panel_target(p, pos);
    OW_ASSERT_EQ_INT(p->farthest, OW_PANEL_MARKERS - 2);
    ow_panel_finish(&sim, EVEN);
    OW_ASSERT_EQ_INT(p->brackets, 1);
    OW_ASSERT_EQ_INT(p->shape_count, OW_PANEL_MARKERS + 2);
    OW_ASSERT_EQ_U32(sim.rng_state, after(4 + 3 * (OW_PANEL_MARKERS + 2)));
    ow_panel_begin(p);
    for (i = 0; i < OW_PANEL_MARKERS; i++) ow_panel_target(p, pos);
    ow_panel_finish(&sim, EVEN);
    OW_ASSERT_EQ_INT(p->shape_count, 2 * OW_PANEL_MARKERS + 1);
}

/* 0x438B00, 0x438B88. All eight slots share the same lifetime,
 * measured in frame ticks. Another hit refreshes the same target. */
static void test_recent_hits(void)
{
    ow_panel *p = fresh();
    ow_panel_hit *h = &p->hits[OW_PANEL_HITS - 1];
    ow_struct_slot *s = &sim.structures.slots[3];
    int i;
    s->hp = 7;
    s->max_hp = 10;
    s->radius = 600;
    s->pos[0] = -1030;
    sim.clock.dt_ticks = 2;
    ow_panel_note_hit(p, OW_HIT_STRUCTURE, 3);
    ow_panel_health_step(&sim);
    OW_ASSERT_EQ_INT(h->life, 118);
    OW_ASSERT_EQ_INT(h->pos[0], -1030);
    OW_ASSERT_EQ_INT(h->height, 600);
    OW_ASSERT_EQ_INT(h->width, 16);
    OW_ASSERT_EQ_INT(h->filled, 11);
    ow_panel_begin(p);
    ow_panel_note_hit(p, OW_HIT_STRUCTURE, 3);
    OW_ASSERT_EQ_INT(h->life, 120);
    OW_ASSERT_EQ_INT(h[-1].life, 0);
    s->max_hp = 128;
    s->hp = 99;
    ow_panel_health_step(&sim);
    OW_ASSERT_EQ_INT(h->width, 64);
    OW_ASSERT_EQ_INT(h->filled, 49);
    s->max_hp = 250;
    s->hp = 125;
    ow_panel_health_step(&sim);
    OW_ASSERT_EQ_INT(h->filled, 32);
    s->hp = 0;
    ow_panel_health_step(&sim);
    OW_ASSERT_EQ_INT(h->life, 0);
    for (i = 0; i <= OW_PANEL_HITS; i++) ow_panel_note_hit(p, OW_HIT_STRUCTURE, i);
    OW_ASSERT_EQ_INT(h->index, 0);
    OW_ASSERT_EQ_INT(p->hits[0].index, OW_PANEL_HITS - 1);
    sim.structures.slots[0].hp = sim.structures.slots[0].max_hp = 32;
    sim.clock.dt_ticks = 120;
    ow_panel_health_step(&sim);
    OW_ASSERT_EQ_INT(h->life, 0);
    OW_ASSERT_EQ_U32(sim.rng_state, 1u);
}

int main(void)
{
    OW_RUN_TEST(test_bars_and_centre);
    OW_RUN_TEST(test_route_time_and_clip);
    OW_RUN_TEST(test_grab_and_sensors);
    OW_RUN_TEST(test_lock_passes);
    OW_RUN_TEST(test_recent_hits);
    OW_RUN_TEST(test_full_scope);
    OW_TEST_FINISH("phase4_panel");
}
