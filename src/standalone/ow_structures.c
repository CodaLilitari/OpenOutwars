/* OpenOutwars: destructible structures and knock-down props.
 * See ow_structures.h for the original routines each function ports. The
 * record layout, the damage and destroy paths and the blast follow the GOG
 * 1.00 disassembly; presentation calls (particles, sounds, the HUD's recent
 * target list at 0x6574CC) become fx and audio events or are left out, and
 * those places are marked. The original's rand() draws in these paths only
 * choose particle counts and kinds; the standalone's generator is not the
 * original's, so those draws are not made (each place is marked). */
#include "standalone/ow_structures.h"
#include "standalone/ow_ai.h"
#include "standalone/ow_combat.h"
#include "standalone/ow_dpc_walk.h"
#include "standalone/ow_proj_core.h"
#include "standalone/ow_sim.h"

#include <string.h>

/* Radius, hit points, armour and looping sound of each level-walk arm that
 * registers a structure, from its call into 0x42671C or the no-sound
 * wrapper 0x42693C (call site in the comment). sound -1 = none. */
typedef struct struct_arm {
    uint16_t lo, hi;
    int16_t  radius, hp, armor, sound;
} struct_arm;

static const struct_arm k_struct_arms[] = {
    { 0x0FA0, 0x0FA0,  320,  10,  0,   -1 }, /* 0x42109B */
    { 0x0FA1, 0x0FA1,  640,  20,  0,   -1 }, /* 0x421833; 0x421180 with sound 0x54 when the u16 at +4 is nonzero */
    { 0x0FA2, 0x0FA2,  320,  30, 10, 0x8B }, /* 0x4210CF */
    { 0x0FA3, 0x0FA3, 6400,  50, 20,   -1 }, /* 0x42119D */
    { 0x0FA6, 0x0FA6,  720,  60, 10, 0x8B }, /* 0x42110E */
    { 0x0FAB, 0x0FAB, 3200, 160, 40,   -1 }, /* 0x4211BA */
    { 0x0FAC, 0x0FAC, 1600,  30,  6, 0x8E }, /* 0x421213 */
    { 0x0FAF, 0x0FAF, 1600,  60,  8, 0x90 }, /* 0x421247 */
    { 0x0FB0, 0x0FB0,  640,  30,  6, 0x54 }, /* 0x421404 */
    { 0x1004, 0x1004,  640,  25,  8,   -1 }, /* 0x4212AF */
    { 0x1008, 0x1008,  240,  10,  0,   -1 }, /* 0x4211DF */
    { 0x100B, 0x100B,  320,  10,  1,   -1 }, /* 0x421362, after 0x427CF0 (not ported) */
    { 0x100C, 0x100C,  320,   2,  0, 0x84 }, /* 0x421311 */
    { 0x100D, 0x100D,  320,   2,  0, 0x85 }, /* 0x421342 */
    { 0x100E, 0x100E,  320,   1,  0, 0x83 }, /* 0x4212E0 */
    { 0x100F, 0x100F,  320,  10,  1,   -1 }, /* 0x421362, after 0x427CF0 (not ported) */
    { 0x1010, 0x1010,  320,  20,  1,   -1 }, /* 0x42137F */
    { 0x1011, 0x1011,  320,  30,  1,   -1 }, /* 0x42139C */
    { 0x1013, 0x1013,  160,  10,  1, 0x91 }, /* 0x4213D0 */
    { 0x1014, 0x1018,  640,  10,  2,   -1 }, /* 0x4216E8 */
    { 0x1019, 0x101E,  160,   6,  1,   -1 }, /* 0x421421 */
    { 0x1022, 0x1022, 3200, 500,  0,   -1 }, /* 0x421261 */
    { 0x1023, 0x1023,  320,  16,  0, 0x98 }, /* 0x421292 */
};

static int32_t wadd(int32_t a, int32_t b)
{
    return (int32_t)((uint32_t)a + (uint32_t)b);
}

static int32_t wsub(int32_t a, int32_t b)
{
    return (int32_t)((uint32_t)a - (uint32_t)b);
}

static uint32_t abs32_u(int32_t v)
{
    return (v < 0) ? (0u - (uint32_t)v) : (uint32_t)v;
}

static uint16_t rd16(const uint8_t *p)
{
    return (uint16_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8));
}

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static void wr16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)(v >> 8);
}

/* idiv by a positive constant: truncates toward zero, as the original does */
static int32_t div_trunc(int32_t v, int32_t d)
{
    return (int32_t)((int64_t)v / (int64_t)d);
}

static uint8_t *struct_node(ow_sim *sim, uint32_t off, uint32_t need)
{
    if (!sim->has_dpc || sim->dpc.raw_data == NULL) return NULL;
    if ((size_t)off + (size_t)need > sim->dpc.raw_size) return NULL;
    return sim->dpc.raw_data + off;
}

static int slot_valid(const ow_sim *sim, int32_t slot)
{
    return sim != NULL && slot >= 0 && slot < OW_STRUCT_SLOTS;
}

/* trigger_event_fire (0x485E2C) with the packet these routines build:
 * kind 2, a = special id, c = 1 attacked / 2 damaged / 3 destroyed */
static void struct_post(ow_sim *sim, uint16_t id, int32_t what)
{
    ow_sim_broadcast_trigger_event(sim, 2u, (int32_t)id, 0, what, 0);
}

static void struct_sound(ow_sim *sim, int32_t sfx, const int32_t pos[3])
{
    ow_sim_audio_event ev;
    memset(&ev, 0, sizeof(ev));
    ev.kind        = OW_SFX_EVT_EXPLOSION;
    ev.sfx_id      = sfx;
    ev.positional  = 1;
    ev.pos[0]      = pos[0];
    ev.pos[1]      = pos[1];
    ev.pos[2]      = pos[2];
    ev.vol_pct     = 100;
    ev.source_slot = -1;
    ow_sim_push_audio_event(sim, &ev);
}

static void struct_fx(ow_sim *sim, uint32_t kind, const int32_t pos[3], int32_t radius,
                      uint32_t ttl_ms)
{
    ow_sim_fx_event fx;
    memset(&fx, 0, sizeof(fx));
    fx.kind      = kind;
    fx.pos[0]    = pos[0];
    fx.pos[1]    = pos[1];
    fx.pos[2]    = pos[2];
    fx.end_pos[0] = pos[0];
    fx.end_pos[1] = pos[1];
    fx.end_pos[2] = pos[2];
    fx.radius    = (float)radius;
    fx.ttl_ms    = ttl_ms;
    fx.weapon_id = -1;
    fx.rgba[0]   = 255u;
    fx.rgba[1]   = 160u;
    fx.rgba[2]   = 64u;
    fx.rgba[3]   = 255u;
    ow_sim_push_fx_event(sim, &fx);
}

void ow_struct_reset(ow_structures *st)
{
    int32_t i;
    if (st == NULL) return;
    for (i = 0; i < OW_STRUCT_SLOTS; i++) {
        ow_struct_slot *s = &st->slots[i];
        s->sound_id = -1; /* +0x19 = 0xFF */
        s->node_off = 0u;
        s->armor    = 0;
        s->active   = 0u;
        /* the original leaves +0x0C..+0x0E, +0x14 and the position as they
         * were; registration writes them before anything reads them */
    }
    st->fell_count      = 0;
    st->count           = 0;
    st->tower_w298      = 0x14;
    st->tower_w29a      = 0x3C;
    st->slot_100d       = -1;
    st->tower_falling   = 0;
    st->tower_w296      = 0;
    st->tower_base_node = 0u;
    st->tower_pos[0]    = 0;
    st->tower_pos[1]    = 0;
    st->tower_pos[2]    = 0;
    /* not part of 0x4265E8: the world byte and the 0x1B89 state are reset
     * with the mission here */
    st->faf_unlocked    = 0u;
    st->tower_node      = 0u;
    st->tower2_falling  = 0;
    st->tower2_node     = 0u;
    st->tower2_pos[0]   = 0;
    st->tower2_pos[1]   = 0;
    st->tower2_pos[2]   = 0;
}

int ow_struct_register(ow_sim *sim, uint32_t node_off, const int32_t pos[3],
                       int32_t radius, int32_t hp, int32_t armor, int32_t sound_id)
{
    ow_structures *st;
    ow_struct_slot *s;
    uint8_t *node;
    uint16_t id = 0u;
    int32_t n;

    if (sim == NULL || pos == NULL) return 0;
    st = &sim->structures;
    n = st->count;
    if (n >= OW_STRUCT_SLOTS) return 0;
    s = &st->slots[n];
    node = struct_node(sim, node_off, 8u);

    s->active   = 1u;
    s->node_off = node_off;
    s->max_hp   = (int16_t)hp;
    s->hp       = (int16_t)hp;
    s->radius   = (int32_t)(int16_t)radius; /* movsx ebx, bx */
    s->armor    = (int16_t)armor;
    s->sound_id = (sound_id < 0) ? -1 : sound_id;
    /* 0x4B6AC4 books the record with the sound system (presentation) */

    if (node != NULL) id = rd16(node + 2);
    if ((id == 0x0FA0u || id == 0x0FA1u) && node != NULL &&
        (size_t)node_off + 0x14u <= sim->dpc.raw_size) {
        /* the radius of the first child: a mesh's +0x28 or a group's +0x10 */
        uint32_t child = 0u;
        if (ow_dpc_walk_ptr(&sim->dpc, rd32(node + 0x10), 0x2Cu, &child)) {
            const uint8_t *c = sim->dpc.raw_data + child;
            if (c[0] == 0u)
                s->radius = (int32_t)rd32(c + 0x28);
            else if (c[0] == 1u)
                s->radius = (int32_t)rd32(c + 0x10);
        }
    }
    s->pos[0] = pos[0];
    s->pos[1] = pos[1];
    s->pos[2] = pos[2];
    /* 0x4B6A94 places the looping sound's emitter (presentation) */
    if (id == 0x0FA2u) s->pos[2] = wadd(s->pos[2], 0x640);
    if (id == 0x0FA6u) s->pos[2] = wadd(s->pos[2], 0x12C0);
    if (id == 0x1004u) s->pos[2] = wadd(s->pos[2], 0x640);
    if (id == 0x0FA3u) {
        s->pos[0] = 0x10440;
        s->pos[1] = 0x13880;
        s->pos[2] = 0x1100;
    }
    if (node != NULL) wr16(node + 4, (uint16_t)n);
    if (id == 0x100Du) st->slot_100d = n;
    st->count = n + 1;
    return 1;
}

/* 0x4269D0: the 0xFA5 list stores the node and writes the list index at +4 */
static void struct_fell_register(ow_sim *sim, uint32_t node_off)
{
    ow_structures *st = &sim->structures;
    uint8_t *node;
    if (st->fell_count >= OW_STRUCT_FELL_CAP) return;
    st->fell_nodes[st->fell_count] = node_off;
    node = struct_node(sim, node_off, 8u);
    if (node != NULL) wr16(node + 4, (uint16_t)st->fell_count);
    st->fell_count++;
}

/* 0x426C40 (the 0xFA9 node) */
static void struct_tower_setup(ow_structures *st, uint32_t node_off)
{
    st->tower_w296      = 0;
    st->tower_w298      = 0x14;
    st->tower_w29a      = 0x3C;
    st->tower_falling   = 0;
    st->tower_node      = node_off;
    st->tower_pos[0]    = 0;
    st->tower_pos[1]    = 0;
    st->tower_pos[2]    = 0;
    st->tower_base_node = 0u;
}

typedef struct struct_level_ctx {
    ow_sim *sim;
    int     registered;
} struct_level_ctx;

static void struct_level_cb(void *user, int32_t id, uint32_t node_off,
                            const int32_t world_pos[3], uint32_t group_off)
{
    struct_level_ctx *c = (struct_level_ctx *)user;
    ow_sim *sim = c->sim;
    size_t a;
    (void)group_off;

    /* The callback's entry gate (0x490388) hands a node to a shell screen
     * control of kind 0xB/0xC (created by spt_parse_file) that asks for its
     * id; levels have no such controls, so every node reaches the arms. */
    if (id == OW_STRUCT_ID_FELL) {
        struct_fell_register(sim, node_off);
        return;
    }
    if (id == 0x0FA9) {
        struct_tower_setup(&sim->structures, node_off);
        return;
    }
    for (a = 0u; a < sizeof(k_struct_arms) / sizeof(k_struct_arms[0]); a++) {
        const struct_arm *arm = &k_struct_arms[a];
        int32_t sound;
        if (id < (int32_t)arm->lo || id > (int32_t)arm->hi) continue;
        sound = arm->sound;
        if (id == 0x0FA1) {
            const uint8_t *node = struct_node(sim, node_off, 8u);
            if (node != NULL && rd16(node + 4) != 0u) sound = 0x54; /* 0x421158 */
        }
        if (ow_struct_register(sim, node_off, world_pos, arm->radius, arm->hp,
                               arm->armor, sound)) {
            c->registered++;
        }
        return;
    }
}

int ow_struct_level_setup(ow_sim *sim)
{
    struct_level_ctx c;
    if (sim == NULL) return 0;
    c.sim = sim;
    c.registered = 0;
    if (!sim->has_dpc || sim->dpc.raw_data == NULL) return 0;
    (void)ow_dpc_walk_level(&sim->dpc, struct_level_cb, &c);
    return c.registered;
}

int32_t ow_struct_find(const ow_sim *sim, uint16_t special_id, int32_t nth)
{
    int32_t i;
    if (sim == NULL || !sim->has_dpc || sim->dpc.raw_data == NULL) return -1;
    for (i = 0; i < sim->structures.count && i < OW_STRUCT_SLOTS; i++) {
        uint32_t off = sim->structures.slots[i].node_off;
        if ((size_t)off + 4u > sim->dpc.raw_size) continue;
        if (rd16(sim->dpc.raw_data + off + 2) != special_id) continue;
        if (nth-- == 0) return i;
    }
    return -1;
}

/* 0x46E30C: destroying a structure reveals the hidden pickups (+0x91) whose
 * distance (vec3_distance) from it is below its radius */
static void struct_reveal_pickups(ow_sim *sim, const int32_t pos[3], int32_t radius)
{
    uint32_t i;
    for (i = 0u; i < sim->pickup_count && i < OW_MIS_MAX_PICKUPS; i++) {
        ow_sim_pickup *pk = &sim->pickups[i];
        if (!pk->active || !pk->hidden) continue;
        if (ow_proj_dist_approx(pos, pk->pos) >= radius) continue;
        pk->hidden = 0;
    }
}

void ow_struct_damage(ow_sim *sim, int32_t slot, int32_t damage)
{
    ow_struct_slot *s;
    uint8_t *node;
    uint16_t id;
    int16_t dmg;

    if (!slot_valid(sim, slot)) return;
    s = &sim->structures.slots[slot];
    if (!s->active || s->max_hp == 0) return;
    node = struct_node(sim, s->node_off, 8u);
    if (node == NULL) return;
    if (node[6] < 2u) { /* fewer than two children: nothing to switch to */
        s->active = 0u;
        return;
    }
    id = rd16(node + 2);
    dmg = (int16_t)(uint16_t)((uint32_t)(uint16_t)damage - (uint32_t)(uint16_t)s->armor);
    if (dmg < 1) {
        struct_post(sim, id, 1);
        return;
    }
    if (id == 0x0FAFu && !sim->structures.faf_unlocked) return;
    /* impact_spawn (0x433B54) with rand() & 1 + 1 records (draw not made) */
    struct_fx(sim, OW_FX_EVT_SPARK_HIT, s->pos, 48, 250u);
    s->hp = (int16_t)(uint16_t)((uint32_t)(uint16_t)s->hp - (uint32_t)(uint16_t)dmg);
    if (s->hp < 0) s->hp = 0;
    if (s->hp > 0) {
        /* the original keeps max(n - 1, (n - 1) * hp / max_hp - 1), so a
         * structure still standing always shows child 0 */
        int32_t n1 = (int32_t)node[6] - 1;
        int32_t b = div_trunc(n1 * (int32_t)s->hp, (int32_t)s->max_hp) - 1;
        if (!(n1 < b)) b = n1;
        ow_dpc_set_node_switch_state(&sim->dpc, s->node_off,
                                     (uint8_t)((uint8_t)(node[6] - 1u) - (uint8_t)b));
        struct_post(sim, id, 2);
        return;
    }
    ow_struct_destroy(sim, slot);
    /* in a network game, 0x466F28 sends message 0xE with the record index */
}

void ow_struct_destroy(ow_sim *sim, int32_t slot)
{
    ow_structures *st;
    ow_struct_slot *s;
    uint8_t *node;
    uint16_t id;

    if (!slot_valid(sim, slot)) return;
    st = &sim->structures;
    s = &st->slots[slot];
    node = struct_node(sim, s->node_off, 8u);
    s->hp = 0;
    if (node == NULL) {
        s->active = 0u;
        return;
    }
    ow_dpc_set_node_switch_state(&sim->dpc, s->node_off, (uint8_t)(node[6] - 1u));
    s->active = 0u;
    /* 0x4B6B40 stops the looping sound when there is one (presentation) */
    id = rd16(node + 2);

    if (id == 0x0FA2u || id == 0x0FA6u || id == 0x1B89u) {
        /* particle_spawn (0x431EC8) size 0xA00, kind 2 or 3 by rand() & 1 (draw not made) */
        struct_fx(sim, OW_FX_EVT_DESTRUCT_COLLAPSE, s->pos, 0xA00, 900u);
        struct_sound(sim, 0x54, s->pos);
        struct_sound(sim, 0x4E, s->pos);
        if (id == 0x0FA2u || id == 0x0FA6u) {
            st->tower_pos[0]    = s->pos[0];
            st->tower_pos[1]    = s->pos[1];
            st->tower_pos[2]    = s->pos[2];
            st->tower_falling   = 1;
            st->tower_base_node = s->node_off;
        } else {
            st->tower2_pos[0]  = s->pos[0];
            st->tower2_pos[1]  = s->pos[1];
            st->tower2_pos[2]  = s->pos[2];
            st->tower2_falling = 1;
            st->tower2_node    = s->node_off;
        }
        ow_dpc_set_node_switch_state(&sim->dpc, s->node_off, (uint8_t)(node[6] - 2u));
    } else {
        int32_t p[3];
        p[0] = s->pos[0];
        p[1] = s->pos[1];
        p[2] = wadd(s->pos[2], div_trunc(s->radius, 3));
        /* rand() is drawn at 0x426285 but its result is not used; then
         * explosion_particle_spawn (0x431E54) and particle_spawn_vel (0x431E0C) */
        struct_fx(sim, OW_FX_EVT_DESTRUCT_COLLAPSE, p, wadd(s->radius, s->radius), 900u);
        if (id == 0x0FA3u || id == 0x1004u || id == 0x0FACu || id == 0x0FAFu) {
            struct_sound(sim, 0x54, s->pos);
            struct_sound(sim, 0x4E, s->pos);
            if (id == 0x0FA3u)
                struct_sound(sim, 0x8D, s->pos);
            else if (id == 0x0FAFu)
                struct_sound(sim, 0x69, s->pos);
        } else if (id == 0x1023u) {
            struct_sound(sim, 0x4E, s->pos);
        } else {
            struct_sound(sim, 0x4F, s->pos);
        }
        if (id == 0x1008u) {
            /* 0x433DC0 / 0x433DF4 move the 0xC08 and 0xC09 marker nodes to
             * (x, y, z - radius / 3) and switch them on (presentation; no
             * shipped level registers 0x1008) */
        } else if (id != 0x100Eu && id != 0x0FA3u) {
            int32_t r5 = wadd(s->radius, wadd(s->radius, wadd(s->radius, wadd(s->radius, s->radius))));
            ow_struct_blast(sim, s->pos, div_trunc(r5, 3),
                            (int32_t)s->max_hp + (int32_t)s->armor);
        }
    }

    struct_post(sim, id, 3);
    struct_reveal_pickups(sim, s->pos, s->radius);
}

void ow_struct_blast(ow_sim *sim, const int32_t pos[3], int32_t radius, int32_t damage)
{
    int16_t dmg = (int16_t)damage;
    uint32_t i;

    if (sim == NULL || pos == NULL || radius < 1) return;

    /* structure_blast (0x425F2C) walks the actor list: every attached live
     * actor within vec3_distance <= radius + its size (its model's bound, or
     * 0xA0 for a player) with a clear world ray to the blast takes the damage
     * through its damage method, with a minimum of 1. A squad that is not
     * tracked member by member stands for them, with 0xA0. */
    for (i = 0u; i < sim->unit_count && i < OW_MIS_MAX_UNITS; i++) {
        const ow_sim_unit *u = &sim->units[i];
        const int32_t eff = (int32_t)dmg - u->armor < 1 ? 1 : (int32_t)dmg - u->armor;
        int32_t at[3];
        ow_ai_hit hit;
        if (!u->active || !u->alive || ow_ai_out_of_sight(sim, i)) continue;
        if ((u->is_player || (int32_t)i == sim->player.unit_index) && u->wingman_count <= 0) {
            continue;
        }
        memcpy(at, pos, sizeof at);
        memset(&hit, 0, sizeof hit);
        hit.damage = eff;
        hit.raw    = dmg;
        if (ow_ai_blast(sim, i, at, radius, OW_AI_BLAST_STRUCTURE, &hit)) continue;
        if (ow_proj_dist_approx(u->pos, pos) > wadd(0xA0, radius)) continue;
        if (sim->has_dpc && sim->dpc.raw_data != NULL) {
            ow_col_ray_result ray;
            if (ow_col_hierarchy_raycast(&sim->dpc, u->pos, pos, 0, &ray) != 0) continue;
        }
        ow_sim_damage_unit(sim, i, eff);
    }
    for (i = 0u; i < OW_SIM_MAX_PLAYERS; i++) {
        ow_sim_remote_player *rp = &sim->players[i];
        if (!rp->active || !rp->alive || rp->hp <= 0) continue;
        if (ow_proj_dist_approx(rp->pos, pos) > wadd(0xA0, radius)) continue;
        if (sim->has_dpc && sim->dpc.raw_data != NULL) {
            ow_col_ray_result ray;
            if (ow_col_hierarchy_raycast(&sim->dpc, rp->pos, pos, 0, &ray) != 0) continue;
        }
        (void)ow_combat_apply_player_hit(sim, (int)i, (int)dmg, 1, -1,
                                         (float)(int16_t)wsub(rp->pos[0], pos[0]),
                                         (float)(int16_t)wsub(rp->pos[1], pos[1]),
                                         (float)(int16_t)wsub(rp->pos[2], pos[2]));
    }

    ow_struct_splash(sim, pos, radius, (int32_t)dmg);
}

void ow_struct_splash(ow_sim *sim, const int32_t pos[3], int32_t radius, int32_t damage)
{
    int16_t dmg = (int16_t)damage;
    int32_t i;

    if (sim == NULL || pos == NULL) return;
    for (i = 0; i < sim->structures.count && i < OW_STRUCT_SLOTS; i++) {
        ow_struct_slot *s = &sim->structures.slots[i];
        uint32_t dx, dy, dz, m;
        if (s->active != 1u || s->hp <= 0) continue;
        dx = abs32_u(wsub(s->pos[0], pos[0]));
        dy = abs32_u(wsub(s->pos[1], pos[1]));
        dz = abs32_u(wsub(s->pos[2], pos[2]));
        /* Chebyshev distance, compared signed after taking the radius off */
        m = (dy >= dz) ? dy : dz;
        if (dx >= m) m = dx;
        if (wsub((int32_t)m, s->radius) > radius) continue;
        ow_struct_damage(sim, i, (int32_t)dmg);
    }
}

void ow_struct_fell_hit(ow_sim *sim, int32_t index, const int32_t pos[3])
{
    uint8_t *node;
    if (sim == NULL || index < 0 || index >= sim->structures.fell_count) return;
    node = struct_node(sim, sim->structures.fell_nodes[index], 8u);
    if (node == NULL || node[7] == 1u) return;
    ow_dpc_set_node_switch_state(&sim->dpc, sim->structures.fell_nodes[index], 1u);
    if (pos != NULL) {
        /* explosion_particle_spawn (0x431E54) size 0x140, kind 2 or 3 by
         * rand() & 1 (draw not made), particle_spawn_vel, then sound 0x4F */
        struct_fx(sim, OW_FX_EVT_EXPLOSION, pos, 0x140, 400u);
        struct_sound(sim, 0x4F, pos);
    }
}

void ow_struct_projectile_hit(ow_sim *sim, int32_t oid, int32_t sid,
                              int32_t damage, const int32_t pos[3])
{
    int16_t dmg = (int16_t)damage;
    int32_t i;

    if (sim == NULL) return;
    if (oid == OW_STRUCT_ID_FELL) ow_struct_fell_hit(sim, sid, pos);
    if (oid < OW_STRUCT_HIT_ID_MIN || oid >= OW_STRUCT_HIT_ID_END) return;
    /* 0x426674: every active record whose node carries this id and sub id */
    for (i = 0; i < OW_STRUCT_SLOTS; i++) {
        const ow_struct_slot *s = &sim->structures.slots[i];
        const uint8_t *node;
        if (!s->active) continue;
        node = struct_node(sim, s->node_off, 8u);
        if (node == NULL) continue;
        if (rd16(node + 2) != (uint16_t)oid || rd16(node + 4) != (uint16_t)sid) continue;
        ow_struct_damage(sim, i, (int32_t)dmg);
        /* 0x438B00(1, i) puts the record on the HUD's recent target list */
    }
}

void ow_struct_destroy_all(ow_sim *sim)
{
    int32_t saved, i;
    if (sim == NULL) return;
    saved = sim->structures.fell_count;
    /* every record, standing or not, as 0x427FF8 does */
    for (i = 0; i < sim->structures.count && i < OW_STRUCT_SLOTS; i++) {
        ow_struct_destroy(sim, i);
    }
    for (i = 0; i < saved && i < OW_STRUCT_FELL_CAP; i++) {
        ow_dpc_set_node_switch_state(&sim->dpc, sim->structures.fell_nodes[i], 1u);
    }
    sim->structures.fell_count = saved;
}
