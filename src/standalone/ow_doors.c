/* OpenOutwars: a level's doors, its lift and its key. See ow_doors.h for the
 * original routines. */
#include "standalone/ow_doors.h"

#include "standalone/ow_dpc_walk.h"
#include "standalone/ow_sim.h"

#include <string.h>

#define DOOR_WAIT 120 /* ticks */

/* The one door of DEAD02 that hums as long as it is open (0x4233EB) */
static const int32_t HUMS[3] = {0, 640, -26080};

static void door_sound(ow_sim *sim, int32_t sound, const int32_t *pos)
{
    ow_sim_audio_event ev;
    memset(&ev, 0, sizeof ev);
    ev.kind        = OW_SFX_EVT_MISSION;
    ev.sfx_id      = sound;
    ev.vol_pct     = 100;
    ev.source_slot = -1;
    if (pos != NULL) {
        ev.positional = 1;
        memcpy(ev.pos, pos, sizeof ev.pos);
    }
    ow_sim_push_audio_event(sim, &ev);
}

static uint8_t *door_node(ow_sim *sim, uint32_t node)
{
    if (node == 0u || !sim->has_dpc || sim->dpc.raw_data == NULL || (size_t)node + 8u > sim->dpc.raw_size)
        return NULL;
    return sim->dpc.raw_data + node;
}

static const int32_t *door_heard(const ow_doors *d, int32_t number)
{
    return d->doors[number].kind == OW_DOOR_PLAIN ? d->heard[number] : d->lock_heard;
}

static int door_is_at(const int32_t a[3], const int32_t b[3])
{
    return a[0] == b[0] && a[1] == b[1] && a[2] == b[2];
}

static int32_t door_word(const uint8_t *p)
{
    return (int32_t)((uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24);
}

/* The arms of the walk through the level (0x420B00) */
static void door_found(void *user, int32_t id, uint32_t node_off, const int32_t world_pos[3], uint32_t group_off)
{
    ow_sim *sim = (ow_sim *)user;
    ow_doors *d = &sim->doors;
    const uint8_t *n = door_node(sim, node_off);
    int32_t number, k;
    (void)world_pos;
    (void)group_off;
    if (n == NULL) return;
    switch (id) {
    case OW_DOOR_PLAIN: /* 0x4214CF, 0x42327C */
    case OW_DOOR_LOCKED:
        number = n[4] | n[5] << 8;
        if (number >= OW_DOORS) return;
        memset(&d->doors[number], 0, sizeof d->doors[number]);
        d->doors[number].node  = node_off;
        d->doors[number].kind  = id;
        d->doors[number].shuts = 1u;
        d->doors[number].there = 1u;
        break;
    case OW_DOOR_KEY: /* 0x474C34 */
        d->key_node = node_off;
        break;
    case OW_DOOR_LIFT: /* 0x423748 */
        d->lift_node  = node_off;
        d->lift_way   = 0;
        d->lift_stage = 0;
        if ((size_t)node_off + 0x10u <= sim->dpc.raw_size) d->lift_from = door_word(n + 0xC);
        break;
    case OW_DOOR_ZONE: /* 0x4AF238 */
    case OW_DOOR_LOCK_ZONE: /* 0x4AF26C */
        if (n[0] != 13u || (size_t)node_off + 0x7Cu > sim->dpc.raw_size) return;
        number = n[5];
        if (id == OW_DOOR_ZONE && number >= OW_DOOR_PLACES) return;
        for (k = 0; k < 3; k++) {
            const int32_t v = door_word(n + 0x70 + k * 4);
            if (id == OW_DOOR_ZONE)
                d->heard[number][k] = v;
            else
                d->lock_heard[k] = v;
        }
        break;
    default:
        break;
    }
}

void ow_doors_level_setup(ow_sim *sim)
{
    memset(&sim->doors, 0, sizeof sim->doors);
    if (sim->has_dpc && sim->dpc.raw_data != NULL) (void)ow_dpc_walk_level(&sim->dpc, door_found, sim);
}

int ow_door_open(ow_sim *sim, int32_t number)
{
    ow_doors *d = &sim->doors;
    ow_door *door;
    const int32_t *at;
    int begins;
    if (number < 0 || number >= OW_DOORS) return 0;
    door = &d->doors[number];
    if (!door->there) return 0;
    at = door_heard(d, number);
    if (door_is_at(at, HUMS) && d->sealed) return 0;
    begins = door->state == OW_DOOR_IS_SHUT || door->state == OW_DOOR_SHUTS;
    door->wait = DOOR_WAIT;
    if (door->state != OW_DOOR_IS_OPEN) door->state = OW_DOOR_OPENS;
    if (begins) {
        static const int32_t nowhere[3] = {0, 0, 0};
        if (door_is_at(at, HUMS))
            door_sound(sim, 0x5C, at);
        else if (door_is_at(at, nowhere))
            door_sound(sim, 0x7F, NULL);
        else
            door_sound(sim, 0x58, at);
    }
    return begins;
}

static void door_shut_sound(ow_sim *sim, int32_t number)
{
    const int32_t *at = door_heard(&sim->doors, number);
    if (!door_is_at(at, HUMS)) door_sound(sim, 0x6E, at); /* that one just stops humming */
}

int ow_door_shut(ow_sim *sim, int32_t number)
{
    ow_door *door;
    int begins;
    if (number < 0 || number >= OW_DOORS) return 0;
    door = &sim->doors.doors[number];
    if (!door->there) return 0;
    begins = door->state == OW_DOOR_IS_OPEN || door->state == OW_DOOR_OPENS;
    if (door->state != OW_DOOR_IS_SHUT) door->state = OW_DOOR_SHUTS;
    if (begins) door_shut_sound(sim, number);
    return begins;
}

void ow_doors_step(ow_sim *sim)
{
    const int32_t dt = sim->clock.dt_ticks > 0 ? sim->clock.dt_ticks : 2;
    int32_t i;
    for (i = 0; i < OW_DOORS; i++) {
        ow_door *door = &sim->doors.doors[i];
        const uint8_t *n;
        if (!door->there || door->state == OW_DOOR_IS_SHUT) continue;
        n = door_node(sim, door->node);
        if (n == NULL) continue;
        if (door->state == OW_DOOR_OPENS) { /* a picture an update */
            if (n[7] < n[6] - 1) {
                ow_dpc_set_node_switch_state(&sim->dpc, door->node, (uint8_t)(n[7] + 1u));
            } else {
                door->wait  = DOOR_WAIT;
                door->state = OW_DOOR_IS_OPEN;
            }
        } else if (door->state == OW_DOOR_SHUTS) {
            if (n[7] > 0u)
                ow_dpc_set_node_switch_state(&sim->dpc, door->node, (uint8_t)(n[7] - 1u));
            else
                door->state = OW_DOOR_IS_SHUT;
        } else if (door->shuts) {
            door->wait -= dt;
            if (door->wait < 1) {
                door->wait = 0;
                door_shut_sound(sim, i);
                door->state = OW_DOOR_SHUTS;
            }
        }
    }
}

void ow_door_ask(ow_sim *sim, int slot, int32_t number)
{
    ow_doors *d = &sim->doors;
    if (slot < 0 || slot >= (int)OW_SIM_MAX_PLAYERS) return;
    d->asked[slot] = 1u;
    if (d->has_key[slot]) {
        if (ow_door_open(sim, number)) door_sound(sim, 0x5A, d->lock_heard);
        return;
    }
    if (slot == sim->local_player_slot) ow_sim_push_text_resource(sim, 180u); /* "Keycard Required" */
    if (!d->asked_before[slot]) door_sound(sim, 0x67, d->lock_heard);
}

void ow_key_take(ow_sim *sim, int slot)
{
    ow_doors *d = &sim->doors;
    if (slot < 0 || slot >= (int)OW_SIM_MAX_PLAYERS) return;
    if (!d->has_key[slot]) {
        d->has_key[slot] = 1u;
        if (slot == sim->local_player_slot) {
            door_sound(sim, 0x68, sim->players[slot].pos);
            ow_sim_push_text_resource(sim, 28413u); /* "Keycard Acquired" */
        }
    }
    /* in a network game it stays for the others */
    if (!sim->mission.multiplayer && door_node(sim, d->key_node) != NULL)
        ow_dpc_set_node_switch_state(&sim->dpc, d->key_node, 1u);
}

/* It goes up a unit a tick for as long as he stands on it, and stays where it
 * is when he leaves it. On its way it sets the mission's first four flags, and
 * near the top the doors 0 and 1 open and stay so. (It hums all the while,
 * sound 0x88, which the port does not play yet.) */
static void lift_flag(ow_sim *sim)
{
    const int32_t flag = sim->doors.lift_stage++;
    sim->flags[flag] = 1u;
    ow_sim_broadcast_trigger_event(sim, 3u, flag, 6, 0, 0);
}

void ow_lift_ride(ow_sim *sim)
{
    static const int32_t PAST[3] = {960, 3520, 6080};
    ow_doors *d = &sim->doors;
    int32_t pos[3];
    d->lift_way += sim->clock.dt_ticks > 0 ? sim->clock.dt_ticks : 2;
    if (d->lift_node == 0u) return;
    while (d->lift_stage < 3 && d->lift_way > PAST[d->lift_stage]) lift_flag(sim);
    if (d->lift_way > 8320) {
        d->doors[0].shuts = d->doors[1].shuts = 0u;
        (void)ow_door_open(sim, 0);
        (void)ow_door_open(sim, 1);
    }
    if (d->lift_stage == 3 && d->lift_way >= 10784) lift_flag(sim);
    if (d->lift_way > 10816) d->lift_way = 10816;
    if (!ow_dpc_node_place(&sim->dpc, d->lift_node, pos)) return;
    pos[2] = d->lift_from + d->lift_way;
    ow_dpc_move_node(&sim->dpc, d->lift_node, NULL, pos);
}
