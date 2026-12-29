/* OpenOutwars: gauges, radar and target markers in the GOG 1.0 frame. */
#include "standalone/ow_panel.h"

#include "standalone/ow_ai.h"
#include "standalone/ow_body_core.h"
#include "standalone/ow_collide.h"
#include "standalone/ow_combat.h"
#include "standalone/ow_hy_rules.h"
#include "standalone/ow_peers.h"
#include "standalone/ow_proj_core.h"
#include "standalone/ow_scene.h"
#include "standalone/ow_sim.h"

#include <string.h>

enum { CONTACT = 1, TARGET = 2, WAYPOINT = 3 };

void ow_panel_reset(ow_panel *p)
{
    int k;
    memset(p, 0, sizeof *p);
    for (k = 0; k < 3; k++) p->at[k] = -10000;
    p->redraw_left = 4; /* mission_run, 0x479D07 */
    p->sweep = -128;
    for (k = 0; k < 4; k++) p->trail[k] = 50;
}

void ow_panel_begin(ow_panel *p)
{
    /* 0x47A9D5..0x47AA4F. Count once per picture, including those
     * played headlessly. Capturing one twice must not change the count. */
    if (++p->redraw_clock > 300) {
        p->redraw_clock = 0;
        p->redraw_left = 4;
    }
    p->redraw_base = p->redraw_left != 0;
    if (p->redraw_base) p->redraw_left--;
    p->count = p->farthest = p->nearest = 0;
    p->shape_count = p->brackets = 0;
    p->named = 0u;
}

/* 0x438B00. Refresh an existing target, otherwise take the last free
 * slot. The order matters when two bars cover the same pixels. */
void ow_panel_note_hit(ow_panel *p, int kind, int32_t index)
{
    ow_panel_hit *available = NULL;
    int i;
    if (index < 0) return;
    for (i = 0; i < OW_PANEL_HITS; i++) {
        ow_panel_hit *h = &p->hits[i];
        if (h->life <= 0) {
            available = h;
        } else if (h->kind == kind && h->index == index) {
            h->life = 120;
            return;
        }
    }
    if (available != NULL) {
        available->kind = kind;
        available->index = index;
        available->life = 120;
    }
}

/* 0x438B88, called at 0x433FAC between the shots and the doors. */
void ow_panel_health_step(ow_sim *sim)
{
    int i;
    for (i = 0; i < OW_PANEL_HITS; i++) {
        ow_panel_hit *h = &sim->picture.panel.hits[i];
        int32_t hp = 0, max_hp = 0;
        if (h->life < 1) continue;
        h->life -= sim->clock.dt_ticks;
        if (h->life < 0) h->life = 0;
        if (h->kind == OW_HIT_ACTOR) {
            hp = ow_ai_actor_health(sim, h->index, h->pos, &max_hp);
            h->height = 192;
        } else if (h->kind == OW_HIT_STRUCTURE && (uint32_t)h->index < OW_STRUCT_SLOTS) {
            const ow_struct_slot *s = &sim->structures.slots[h->index];
            hp = s->hp;
            max_hp = s->max_hp;
            memcpy(h->pos, s->pos, sizeof h->pos);
            h->height = s->radius;
        }
        if (hp <= 0 || max_hp <= 0) {
            h->life = 0;
        } else if (max_hp >= 32 && max_hp <= 128) {
            h->width = max_hp / 2;
            h->filled = hp / 2;
        } else {
            h->width = max_hp < 32 ? 16 : 64;
            h->filled = (int32_t)(((double)h->width / max_hp) * hp);
            if (h->filled > h->width) h->filled = h->width;
        }
    }
}

/* hud_compass_marker_push (0x43EBE4). The radar and the brackets receive
 * identical lists. While there is room each index starts at slot zero. Only
 * after a replacement does the game search all twenty slots again. */
static void panel_add(ow_panel *p, int kind, const int32_t pos[3], int32_t distance, int friendly)
{
    const int full = p->count == OW_PANEL_MARKERS;
    const int i = full ? p->farthest : p->count;
    ow_panel_marker *m = &p->markers[i];
    if (full && kind == CONTACT && distance >= m->distance) return;
    m->kind = kind;
    m->distance = distance;
    m->friendly = friendly;
    memcpy(m->pos, pos, sizeof m->pos);
    if (!full) {
        if (kind == CONTACT && distance > p->markers[p->farthest].distance) p->farthest = i;
        if (kind == WAYPOINT && distance < p->markers[p->nearest].distance) p->nearest = i;
        p->count++;
    } else {
        int32_t farthest = -1, nearest = 0xFFFF;
        int k;
        for (k = 0; k < p->count; k++) {
            const ow_panel_marker *other = &p->markers[k];
            if (other->kind == CONTACT && other->distance > farthest) {
                farthest = other->distance;
                p->farthest = k;
            }
            if (other->kind == WAYPOINT && other->distance < nearest) {
                nearest = other->distance;
                p->nearest = k;
            }
        }
    }
}

/* 0x4723F4 with the kind 3: the ball of a network game (0x47A322) */
void ow_panel_waypoint(ow_panel *p, const int32_t pos[3])
{
    panel_add(p, WAYPOINT, pos, ow_proj_dist_approx(p->at, pos), 0);
}

/* 0x46E4D0, after checking which waypoints he has reached, before his
 * position is passed to the HUD. Only the waypoints on his route count. */
void ow_panel_route(ow_sim *sim)
{
    ow_panel *p = &sim->picture.panel;
    uint32_t i;
    for (i = 0u; i < sim->player_area_count; i++) {
        const uint32_t n = sim->player_area_nav[i];
        const ow_mis_nav_point *np;
        if (sim->player_area_done[i] || n >= sim->mission.nav_count) continue;
        np = &sim->mission.nav_points[n];
        if ((np->flags & 1u) == 0u) ow_panel_waypoint(p, np->world_pos);
    }
}

void ow_panel_target(ow_panel *p, const int32_t pos[3])
{
    panel_add(p, TARGET, pos, ow_proj_dist_approx(p->at, pos), 0);
}

/* From how far off somebody is noticed who shows so much (0x4722FC, 0x47247C) */
static int32_t panel_range(const ow_sim *sim, int32_t signature)
{
    const int32_t percent = ow_sim_sensor_percent(sim);
    return sim->player.combat.sensor_shield_ticks > 0 || percent == 1000
                        ? 32000 : (int32_t)((uint32_t)signature * (uint32_t)percent) / 100;
}

/* 0x4722FC, 0x441340. Only these distances are divided by 32. */
void ow_panel_actor(ow_sim *sim, const int32_t pos[3], int32_t signature, int32_t side)
{
    ow_panel *p = &sim->picture.panel;
    const int32_t distance = ow_proj_dist_approx(p->at, pos) / 32;
    if (distance <= panel_range(sim, signature))
        panel_add(p, CONTACT, pos, distance, side == sim->player.combat.team);
}

/* 0x47247C, 0x441340. Another player's name: he is noticed, no more than 1,000 away and no more than 80
 * degrees to one side, and there is nothing of the level in between. The ray leaves something where the
 * next one's body looks for the slope under his nose (0x43134A). */
void ow_panel_name(ow_sim *sim, int slot, int32_t signature)
{
    ow_panel *p = &sim->picture.panel;
    const int32_t *at = sim->players[slot].pos;
    const int32_t away = ow_proj_dist_approx(p->at, at);
    const uint8_t bit = (uint8_t)(1u << slot);
    ow_col_ray_result ray;
    int32_t to[3];
    int16_t ang[3];
    int k, hidden = 0;
    if (away / 32 > panel_range(sim, signature) || (int16_t)(away / 32) > 1000) return;
    for (k = 0; k < 3; k++) to[k] = (int32_t)((uint32_t)at[k] - (uint32_t)p->at[k]);
    ow_hy_vec3_to_angles(to, away, ang);
    k = ow_body_angle_wrap_16((int32_t)ang[2] - p->yaw);
    if (k > 910 || k < -910) return;
    if (sim->has_dpc) {
        hidden = ow_col_hierarchy_raycast(&sim->dpc, p->at, at, 1, &ray);
        if (ray.leaves) sim->shot_left = ray.left;
    }
    if (hidden) {
        p->seen &= (uint8_t)~bit;
    } else {
        p->seen |= bit;
        p->named |= bit;
    }
}

/* 0x4412D0, 0x47175A */
void ow_panel_trail(ow_sim *sim, int32_t signature)
{
    ow_panel *p = &sim->picture.panel;
    p->sweep += 128;
    if (p->sweep > 2048) p->sweep -= 4096;
    memmove(p->trail, p->trail + 1, 3 * sizeof p->trail[0]);
    p->trail[3] = (int32_t)((uint32_t)signature * (uint32_t)ow_sim_sensor_percent(sim)) / 100;
}

/* 0x43E6D0. Size first, then the two coordinates. The normal panel sets
 * the jitter mask to zero, but the original still samples all three. */
static void panel_shape(ow_sim *sim, int kind, int32_t x, int32_t y, int32_t size, uint32_t rgb, uint32_t mask)
{
    ow_panel *p = &sim->picture.panel;
    ow_panel_shape *s = &p->shapes[p->shape_count++];
    s->kind = kind;
    s->size = size + (int32_t)(ow_sim_next_rand(sim) & mask);
    s->x = x + (int32_t)(ow_sim_next_rand(sim) & mask);
    s->y = y + (int32_t)(ow_sim_next_rand(sim) & mask);
    s->rgb[0] = (uint8_t)(rgb >> 16);
    s->rgb[1] = (uint8_t)(rgb >> 8);
    s->rgb[2] = (uint8_t)rgb;
}

static uint32_t panel_colour(const ow_panel_marker *m)
{
    return m->friendly ? 0x00F800u : 0xF80000u;
}

/* 0x43EE14: through the same camera as the scene. The view rectangle
 * comes back fresh on each call to 0x4E0704. Its last ten rows are out. */
static void panel_brackets(ow_sim *sim, const int32_t turned[9])
{
    ow_panel *p = &sim->picture.panel;
    int32_t mat[9];
    const int w = OW_SCENE_WIDTH / 2, h = OW_SCENE_HEIGHT / 2;
    int i;
    ow_scene_projection(turned, mat);
    for (i = 0; i < p->count; i++) {
        const ow_panel_marker *m = &p->markers[i];
        const int nav = m->kind == WAYPOINT && i == p->nearest;
        uint32_t colour = panel_colour(m);
        int32_t at[3], v[3], x, y;
        int k;
        if (!nav && m->kind != TARGET) continue;
        if (nav) {
            const int32_t d = m->distance;
            const uint32_t rate = d >= 32000 ? 2000u : d >= 16000 ? 1500u : d >= 9600 ? 1000u :
                                  d >= 6400 ? 500u : d >= 3200 ? 300u : 0u;
            /* 0x43EEED reads timeGetTime. Use the mission's sampled clock.
             * Summing rounded frame lengths drifts by a whole flash. */
            const uint32_t now = (uint32_t)(sim->mission_timer.accum_us / 1000u);
            colour = 0x0000F8u;
            if (now - p->last_flash_ms >= rate) {
                p->last_flash_ms = now;
                colour = 0xFFFFFFu;
            }
        }
        for (k = 0; k < 3; k++) at[k] = (int32_t)((uint32_t)m->pos[k] - (uint32_t)sim->camera.pos[k]);
        ow_col_mat3_mul_vec(mat, at, v);
        if (v[2] <= 0) continue;
        x = (int16_t)((int32_t)((uint32_t)w * (uint32_t)v[0]) / v[2] + w);
        y = (int16_t)((int32_t)((uint32_t)h * (uint32_t)v[1]) / v[2] + h);
        if (x > 0 && x < 2 * w - 1 && y > 0 && y < 2 * h - 11)
            panel_shape(sim, 3, x, y, 10, colour, 0u);
    }
    p->brackets = p->shape_count;
}

/* 0x43E30C. A gauge without a range stays empty and needs no jitter. */
static void panel_bar(ow_sim *sim, int index, int32_t value, int32_t maximum, uint32_t mask)
{
    ow_panel_bar *bar = &sim->picture.panel.bars[index];
    bar->maximum = maximum;
    bar->value = value < 0 ? 0 : value > maximum ? maximum : value;
    if (maximum != 0) bar->value += (int32_t)(ow_sim_next_rand(sim) & mask);
}

static void panel_bars(ow_sim *sim)
{
    const ow_sim_player *player = &sim->player;
    const ow_suit_spec *suit = ow_suit_get(player->combat.suit_class);
    int32_t ui = -1, hp[2] = {0, 0};
    int m = -1;
    ow_ai_member_view mate;
    while (ow_ai_next_mate(sim, &ui, &m, &mate)) hp[mate.number != 0] = mate.hp;
    panel_bar(sim, 0, player->hp, player->max_hp, 0u);
    panel_bar(sim, 1, player->armor, player->max_armor, 0u);
    panel_bar(sim, 2, hp[0], 50, 0u);
    panel_bar(sim, 3, hp[1], 50, 0u);
    panel_bar(sim, 4, player->jet_fuel, suit != NULL ? suit->max_fuel : 0, 0u);
}

/* 0x43B270 with the first endpoint at the middle of the radar. A ray
 * meeting two edges is tested against the vertical edge first. */
static void panel_clip(int32_t *x, int32_t *y)
{
    const int32_t dx = *x - 70, dy = *y - 425;
    if (*x < 39 || *x > 102) {
        const int32_t edge = *x < 39 ? 39 : 102;
        const int32_t at = (int32_t)((double)(edge - 70) * ((double)dy / dx) + 425.5);
        if (at >= 395 && at <= 456) {
            *x = edge;
            *y = at;
        }
    }
    if (dy < -30 || dy > 31) {
        const int32_t edge = dy < -30 ? 395 : 456;
        const int32_t at = (int32_t)((double)(edge - 425) * ((double)dx / dy) + 70.5);
        if (at >= 39 && at <= 102) {
            *x = at;
            *y = edge;
        }
    }
}

static void panel_waypoint(ow_sim *sim, int nearest, int32_t x, int32_t y)
{
    int shape = 3, size = 3;
    panel_clip(&x, &y);
    if (nearest) {
        x = x < 43 ? 43 : x > 98 ? 98 : x;
        y = y < 399 ? 399 : y > 449 ? 449 : y;
        if (x == 43) { shape = 7; x++; }
        else if (x == 98) { shape = 8; x--; }
        else if (y == 399) { shape = 6; y++; }
        else if (y == 449) { shape = 5; y--; }
        if (shape != 3) size = 4;
    } else if (x < 43 || x > 98 || y < 399 || y > 449) {
        return;
    }
    panel_shape(sim, shape, x, y, size, 0x0000F8u, 0u);
}

/* Radar (0x43F878) in the 640 by 480 panel. The 63 by 61 scope runs from
 * (39,395) through (101,455). Only for Y does it divide the scale first. */
static void panel_radar(ow_sim *sim)
{
    ow_panel *p = &sim->picture.panel;
    /* 0x471C1B uses the body's +0x2A8. In a grab the actor's +0x34
     * already faces where the captor has put him (0x41CEAC). */
    const ow_body_state *body = &sim->player.combat.body;
    const int16_t angles[3] = {0, 0, body->carried ? body->carried_ang[2] : body->angles[2]};
    const int32_t scale = 200 * 61 / 32;
    int32_t mat[9];
    int i;
    ow_col_angles_to_matrix(angles, mat);
    for (i = 0; i < p->count; i++) {
        const ow_panel_marker *m = &p->markers[i];
        int32_t at[3], v[3], x, y;
        at[0] = (int32_t)((uint32_t)m->pos[0] - (uint32_t)p->at[0]);
        at[1] = (int32_t)((uint32_t)m->pos[1] - (uint32_t)p->at[1]);
        at[2] = 1000;
        ow_col_mat3_mul_vec(mat, at, v);
        if (v[2] <= 0) continue;
        x = 70 + v[0] * scale / v[2] / 100;
        y = 425 - (scale / 100) * v[1] / v[2];
        if (m->kind == WAYPOINT)
            panel_waypoint(sim, i == p->nearest, x, y);
        else if (x > 42 && x < 98 && y > 398 && y < 452)
            panel_shape(sim, m->kind == CONTACT ? 2 : 3, x, y, 1, panel_colour(m), 0u);
    }
    panel_shape(sim, 4, 70, 425, 19, 0x646464u, 0u);
}

/* 0x4424E0 in software mode, before sound_frame (0x4AE960). */
void ow_panel_finish(ow_sim *sim, const int32_t turned[9])
{
    sim->picture.panel.shape_count = 0;
    panel_brackets(sim, turned);
    panel_bars(sim);
    if (ow_peers_rule(sim, OW_PEER_RULE_RADAR)) panel_radar(sim); /* 0x442595 */
}
