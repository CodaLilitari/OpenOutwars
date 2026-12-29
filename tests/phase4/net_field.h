#ifndef OW_TEST_NET_FIELD_H
#define OW_TEST_NET_FIELD_H

/* A small field for network games: ten marks for each side, two bases with a flag, a ball and two pickups */

#include "stage.h"

#include "standalone/ow_peers.h"

enum { MARKS = 10 };

/* The field from above: blue starts in the west, red in the east and whoever has no team in the north.
 * Each of the two has a base, and there is what they fight for: a flag in each, and a ball in the middle. */
static inline stage *field_new(void)
{
    static const small_box ground = {-6000, 6000, -6000, 6000, -400, 0};
    static const small_box base[2] = {{-5600, -4400, -600, 600, -10, 400}, {4400, 5600, -600, 600, -10, 400}};
    static const int16_t types[OW_PEER_THINGS] = {OW_ITEM_FLAG_BLUE, OW_ITEM_FLAG_RED, OW_ITEM_CYBALL};
    static const int32_t homes[OW_PEER_THINGS] = {-5000, 5000, 0};
    stage *s = stage_bare();
    ow_mis_mission *mis = s->mis;
    int k;
    small_hang(&s->level, SMALL_THINGS, small_solid(&s->level, 0u, ground));
    (void)small_zone(&s->level, 0xC21u, 1u, base[0], 3u, 0u);
    (void)small_zone(&s->level, 0xC22u, 2u, base[1], 3u, 0u);
    small_mission(mis, -5000, -4500, 0);
    mis->multiplayer = 1;
    for (k = 1; k < 3 * MARKS; k++) {
        const int side = k / MARKS;
        const int32_t along = -4500 + k % MARKS * 1000;
        const uint32_t u = add_unit(mis, "Mark", 0x64, side, 1u, 0u, side == 2 ? along : side ? 5000 : -5000,
                                    side == 2 ? 3000 : along, 0);
        mis->units[u].flags = 0x21u;
    }
    for (k = 0; k < OW_PEER_THINGS; k++) {
        ow_mis_object *o = &mis->objects[mis->object_count++];
        o->type_id      = types[k];
        o->world_pos[0] = homes[k];
        o->world_pos[2] = 10;
    }
    for (k = 0; k < 2; k++) {
        ow_mis_pickup *p = &mis->pickups[mis->pickup_count++];
        p->item_id         = k ? OW_ITEM_ARMOR : OW_ITEM_HEALTH;
        p->collision_range = 3;
        p->world_pos[1]    = k ? -3000 : -2000;
    }
    small_load(&s->level, &s->scene);
    ow_sim_init(s->sim);
    small_check(ow_sim_load(s->sim, "field", mis, &s->scene, NULL, 5u) == 0, "the field does not load");
    return s;
}

#endif /* OW_TEST_NET_FIELD_H */
