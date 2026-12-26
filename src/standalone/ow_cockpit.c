/* The original's software panel, before the Windows text layer. The
 * frontmost packet wins. Keep its coverage when drawing the scene
 * behind the instrument cutouts. */
#include "standalone/ow_classic.h"

#include "standalone/ow_collide.h"
#include "standalone/ow_panel.h"
#include "standalone/ow_sim.h"

#include <string.h>

static uint16_t rgb(int r, int g, int b)
{
    return (uint16_t)((r >> 3) << 11 | (g >> 2) << 5 | (b >> 3));
}

/* 0x4F9FC4. Pixels become 32nds with a margin of 16 on either side. */
static void point(ow_poly *p, int i, int x, int y)
{
    p->corners[i][0] = x * 32 + 512;
    p->corners[i][1] = y * 32 + 512;
}

static void line(ow_tiles *tiles, uint16_t colour, int x, int y, int u, int v)
{
    ow_poly p = {0};
    p.count = 2;
    p.colour = colour;
    point(&p, 0, x, y);
    point(&p, 1, u, v);
    ow_tiles_draw(tiles, &p);
}

static void quad(ow_tiles *tiles, uint16_t colour, int x, int y, int right, int bottom, int right_bottom)
{
    ow_poly p = {0};
    p.count = 4;
    p.colour = colour;
    point(&p, 0, x, y);
    point(&p, 1, right, y);
    point(&p, 2, right, right_bottom);
    point(&p, 3, x, bottom);
    ow_tiles_draw(tiles, &p);
}

/* 0x4FB4D0: 7C packets. The last byte pair gives the far edge, with
 * integer quotients in 12 fractional bits. The centre of the last dot
 * need not be the last texel. The palette's index 255 is transparent. */
static void sprite(ow_tiles *tiles, const ow_dpc_hud_sprite *s, int offset, int x, int y, int w, int h)
{
    ow_poly p = {0};
    int32_t u = s->u0, v = s->v0;
    if (!s->valid || s->tex_slot < 0 || offset < 0) return;
    p.count = 4;
    p.texture = offset + s->tex_slot;
    p.flags = OW_POLY_TEXTURED | OW_POLY_KEYED | OW_POLY_CLEAR;
    point(&p, 0, x, y);
    point(&p, 1, x + w, y);
    point(&p, 2, x + w, y + h);
    point(&p, 3, x, y + h);
    memcpy(p.at, p.corners, sizeof p.at);
    p.uv[0][0] = u << 12;
    p.uv[1][0] = p.uv[2][0] = ((u + s->du) & 255) << 12;
    p.uv[0][1] = p.uv[1][1] = v << 12;
    p.uv[2][1] = ((v + s->dv) & 255) << 12;
    ow_tiles_draw(tiles, &p);
}

/* 0x43E6D0. The duplicated strokes of a cross or arrow cannot change
 * a second pixel in software. */
static void blip(ow_tiles *t, const ow_panel_shape *s)
{
    const int x = s->x, y = s->y, d = s->size;
    const uint16_t c = rgb(s->rgb[0], s->rgb[1], s->rgb[2]);
    int a;
    switch (s->kind) {
    case 2:
        line(t, c, x - d, y - d, x - d, y + d);
        line(t, c, x - d, y + d, x + d, y + d);
        line(t, c, x + d, y + d, x + d, y - d);
        line(t, c, x + d, y - d, x - d, y - d);
        break;
    case 3:
        line(t, c, x, y - d, x - d, y);
        line(t, c, x - d, y, x, y + d);
        line(t, c, x, y + d, x + d, y);
        line(t, c, x + d, y, x, y - d);
        break;
    case 4:
        line(t, c, x - d, y, x + d, y);
        line(t, c, x, y - d, x, y + d);
        break;
    case 5:
    case 6:
        a = s->kind == 5 ? y - d : y + d;
        line(t, c, x - d, a, x, y);
        line(t, c, x + d, a, x, y);
        break;
    case 7:
    case 8:
        a = s->kind == 7 ? x + d : x - d;
        line(t, c, a, y - d, x, y);
        line(t, c, a, y + d, x, y);
        break;
    }
}

/* The four most recent readings make three segments in 0x4403C0.
 * The centre to which the fourth would run is never submitted. */
static int radar_axis(int wave, int reading, int span)
{
    const int part = (int)((int64_t)wave * reading / 1000 * span / 8192);
    return part >= span / 2 ? span / 2 - 1 : part <= -span / 2 ? 1 - span / 2 : part;
}

static void radar(ow_tiles *t, const ow_panel *p)
{
    int i, a = 0, b = 0;
    for (i = p->brackets; i + 1 < p->shape_count; i++) blip(t, &p->shapes[i]);
    for (i = 0; i < 4; i++) {
        const int angle = p->sweep + i * 128;
        const int x = 70 + radar_axis(ow_col_sin_4c51c4(angle), p->trail[i], 63);
        const int y = 425 + radar_axis(-ow_col_cos_4c5230(angle), p->trail[i], 61);
        if (i > 0) line(t, rgb(0, 30 + 50 * i, 0), a, b, x, y);
        a = x;
        b = y;
    }
    if (p->shape_count > p->brackets) blip(t, &p->shapes[p->shape_count - 1]);
    quad(t, 0, 39, 395, 102, 457, 457);
}

/* 0x43E30C. A bar with no range or less than a line of fill is empty. */
static void gauge(ow_tiles *t, const ow_panel_bar *b, int x, int y, int right, int bottom, uint16_t colour)
{
    const int amount = b->maximum > 0 ? (int)((int64_t)(bottom - y) * b->value / b->maximum) : 0;
    if (amount > 0) quad(t, colour, x, bottom - amount, right, bottom, bottom);
    quad(t, 0, x, y, right, bottom, bottom);
}

/* 0x474CC0 and 0x4392D0. The player's aim and his suit can point
 * in different directions. Use the scene's fixed-point projection. */
static int project(const ow_mesh_frame *f, const int32_t pos[3], const int32_t mat[9],
                   int aim, int *x, int *y)
{
    static const int32_t ahead[3] = {0, 0x7D00, 0};
    int32_t at[3], v[3];
    int i;
    ow_col_mat3_mul_vec_t(mat, ahead, at);
    for (i = 0; i < 3; i++) at[i] = (int32_t)((uint32_t)at[i] + (uint32_t)pos[i] + (uint32_t)f->at[i]);
    ow_col_mat3_mul_vec(f->turned, at, v);
    if (!aim && v[2] <= 0) return 0;
    if (v[2] < 0) v[2] = -v[2];
    if (!v[2]) v[2] = 50;
    *x = (int32_t)(320u * (uint32_t)v[0]) / v[2] + 320;
    *y = (int32_t)(202u * (uint32_t)v[1]) / v[2] + 202;
    return 1;
}

/* 0x4391C4, to a rectangle inset by two pixels. Clip vertically first. */
static int clip_point(int *x, int *y)
{
    const int dx = *x - 320, dy = *y - 202;
    if (*x >= 2 && *x <= 636 && *y >= 2 && *y <= 400) return 0;
    if (*y < 2 || *y > 400) {
        *y = *y < 2 ? 2 : 400;
        *x = (int)((*y - 202) * ((double)dx / dy) + 320.0);
    }
    if (*x < 2 || *x > 636) {
        *x = *x < 2 ? 2 : 636;
        *y = (int)((*x - 320) * ((double)dy / dx) + 202.0);
    }
    return 1;
}

/* 0x4AD9E0 rejects the whole sight stroke if either end is outside
 * the horizontal bounds or on or beyond the top or bottom edge. */
static void sight_line(ow_tiles *t, uint16_t colour, int x, int y, int u, int v)
{
    if (x >= 0 && x < OW_SCENE_WIDTH && u >= 0 && u < OW_SCENE_WIDTH &&
        y > 0 && y < OW_SCENE_HEIGHT - 1 && v > 0 && v < OW_SCENE_HEIGHT - 1)
        line(t, colour, x, y, u, v);
}

static void sights(const ow_classic *c, const ow_sim *sim)
{
    const ow_sim_player *player = &sim->player;
    const ow_body_state *body = &player->combat.body;
    const ow_mesh_frame *f = &c->scene.frame;
    const uint16_t colour = player->combat.target_in_range ? rgb(248, 0, 0) : rgb(0, 248, 0);
    int32_t mat[9];
    int x, y, i, j;
    if (!body->initialized) return;
    ow_col_angles_to_matrix(body->aim, mat);
    if (project(f, player->pos, mat, 1, &x, &y)) {
        x = (int16_t)x;
        y = (int16_t)y;
        for (i = -1; i <= 1; i += 2)
            for (j = -1; j <= 1; j += 2)
                sight_line(c->tiles, colour, x + i * 6, y + j * 6, x + i * 3, y + j * 3);
    }
    if (project(f, player->pos, body->obj_rot, 0, &x, &y)) {
        const uint16_t edge = clip_point(&x, &y) ? rgb(220, 220, 220) : rgb(200, 200, 0);
        sight_line(c->tiles, edge, x - 1, y - 3, x - 3, y - 1);
        sight_line(c->tiles, edge, x + 3, y - 1, x + 1, y - 3);
        sight_line(c->tiles, edge, x - 1, y + 3, x - 3, y + 1);
        sight_line(c->tiles, edge, x + 3, y + 1, x + 1, y + 3);
    }
}

/* 0x438D54, after the sights. The lower fifth of the lower half of
 * the view does not accept bars. Each colour is clipped separately. */
static void health_part(ow_tiles *t, int64_t l, int64_t r, int64_t y, uint16_t colour)
{
    if (r <= 0 || l >= OW_SCENE_WIDTH || y <= 0 || y - 4 >= 202.0 + 202.0 * 0.8) return;
    if (l < 1) l = 1;
    if (r >= OW_SCENE_WIDTH) r = OW_SCENE_WIDTH - 1;
    if (l < r) quad(t, colour, (int)l, y > 5 ? (int)y - 4 : 1, (int)r, (int)y, (int)y);
}

static void health(const ow_classic *c, const ow_panel *p)
{
    const ow_mesh_frame *f = &c->scene.frame;
    int i;
    for (i = 0; i < OW_PANEL_HITS; i++) {
        const ow_panel_hit *h = &p->hits[i];
        int32_t at[3], v[3];
        int64_t x, y;
        int j;
        if (h->life < 1 || h->width <= 0) continue;
        for (j = 0; j < 3; j++) at[j] = (int32_t)((uint32_t)h->pos[j] + (uint32_t)f->at[j]);
        ow_col_mat3_mul_vec(f->turned, at, v);
        if (v[2] < 1 || v[2] > 0x6400) continue;
        x = 320LL + (int32_t)(320u * (uint32_t)v[0]) / v[2] - h->width / 2;
        y = 202LL + (int32_t)(202u * (uint32_t)v[1]) / v[2] - (int32_t)(202u * (uint32_t)h->height) / v[2];
        if (h->filled > 0) health_part(c->tiles, x, x + h->filled, y, rgb(0, 200, 0));
        if (h->filled < h->width) health_part(c->tiles, x + h->filled, x + h->width, y, rgb(200, 0, 0));
    }
}

/* 0x4424E0 in software mode. At 0x47A9D5 the original refreshes the
 * fixed panel for four pictures at startup and at each wrap past 300.
 * A music switch at the end of a frame requests the next four.
 * Refresh it also on the first capture after a gap in rendering. */
void ow_classic_cockpit(ow_classic *c, const ow_sim *sim, uint16_t *pixels)
{
    static const int pieces[OW_DPC_HUD_PANEL_COUNT][4] = {
        {0, 404, 199, 76}, {199, 404, 57, 76}, {256, 404, 176, 76},
        {432, 404, 80, 76}, {512, 404, 128, 76},
        {0, 352, 199, 52}, {432, 352, 80, 52}, {512, 352, 128, 52}
    };
    static const int icons[OW_SIM_MAX_WEAPON_SLOTS] = {180, 229, 277, 325, 373, 420};
    const ow_dpc_hud_art *art = &sim->dpc.hud_art;
    const ow_panel *p = &sim->picture.panel;
    const int offset = sim->picture.level.mesh.textures;
    const int hp = sim->player.hp, q = sim->player.max_hp / 4;
    const int damage = hp <= 0 ? 4 : hp < q ? 3 : hp < q * 2 ? 2 : hp < q * 3 ? 1 : 0;
    const uint16_t green = rgb(23, 140, 21);
    ow_tiles *t = c->tiles;
    int i;
    ow_tiles_use(t, c->textures.pictures, c->textures.count, NULL, 0);
    if (c->panel_tick == 0u || p->redraw_base ||
        (sim->tick != c->panel_tick && sim->tick != c->panel_tick + 1u)) {
        ow_tiles_begin_panel(t, pixels, 640, 480, 0);
        for (i = 0; i < 5; i++)
            sprite(t, &art->panels[i], offset, pieces[i][0], pieces[i][1], pieces[i][2], pieces[i][3]);
    }
    c->panel_tick = sim->tick;
    /* 0x47AA5E starts fresh coverage after painting the fixed pieces.
     * Gauges and the radar may now draw in front of their backgrounds. */
    ow_tiles_begin_panel(t, pixels, 640, 480, 1);
    quad(t, rgb(0, 34, 0), 179, 466, 458, 479, 470);
    quad(t, rgb(0, 41, 0), 179, 466, 458, 479, 479);
    sprite(t, &art->damage[damage], offset, 532, 392, 50, 80);
    for (i = 0; i < p->brackets; i++) blip(t, &p->shapes[i]);
    gauge(t, &p->bars[0], 591, 401, 603, 468, green);
    gauge(t, &p->bars[1], 501, 415, 511, 466, green);
    gauge(t, &p->bars[2], 132, 417, 141, 468, green);
    gauge(t, &p->bars[3], 156, 416, 165, 468, green);
    gauge(t, &p->bars[4], 474, 415, 484, 466, rgb(232, 135, 0));
    radar(t, p);
    for (i = 0; i < (int)OW_SIM_MAX_WEAPON_SLOTS; i++) {
        const int id = sim->player.combat.weapon_ids[i];
        const int active = i == sim->player.combat.active_weapon_slot;
        const int idx = (id >= 0 && id < 20 ? id * 2 : 40) + active;
        sprite(t, &art->weapons[idx], offset, icons[i], 421, 42, 39);
    }
    for (i = 5; i < (int)OW_DPC_HUD_PANEL_COUNT; i++)
        sprite(t, &art->panels[i], offset, pieces[i][0], pieces[i][1], pieces[i][2], pieces[i][3]);
    ow_tiles_scene(t, OW_SCENE_HEIGHT - 1);
    sights(c, sim);
    health(c, p);
}
