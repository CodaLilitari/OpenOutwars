/* OpenOutwars: what smokes, burns and glows. See ow_effects.h for the
 * original's routines; src/hook/mission.c has them transcribed one by one. */
#include "standalone/ow_effects.h"

#include "standalone/ow_dpc_walk.h"

#include <math.h>
#include <string.h>

enum { TICKS = 6 }; /* a cloud's picture stays for as many 60ths of a second */

/* ---- the pictures --------------------------------------------------------- */

/* Which numbers in a level say what (0x420B00). 2500 and so on are the things
 * that lie about; whatever has no picture of its own shares the last one. */
static const struct {
    uint16_t number;
    uint8_t  album, row;
} WHAT[] = {
    {0xBC2, OW_FX_CLOUD, OW_CLOUD_BLAST},  {0xBC3, OW_FX_CLOUD, OW_CLOUD_BLAST_2}, {0xBC4, OW_FX_CLOUD, OW_CLOUD_PLASMA},
    {0xBD6, OW_FX_CLOUD, OW_CLOUD_PUFF},   {0xBD7, OW_FX_CLOUD, OW_CLOUD_SPARKS},  {0xBC6, OW_FX_CLOUD, OW_CLOUD_STING},
    {0xBC7, OW_FX_CLOUD, OW_CLOUD_SEEKER}, {0xBE0, OW_FX_CLOUD, OW_CLOUD_BLOOD},   {0xBEA, OW_FX_CLOUD, OW_CLOUD_SMOKE},
    {0xBEA, OW_FX_CLOUD, OW_CLOUD_TRAIL},  {0xBFF, OW_FX_CLOUD, OW_CLOUD_FLAMES},  {0xC26, OW_FX_CLOUD, OW_CLOUD_ARRIVAL},
    {0xBBB, OW_FX_CLOUD, OW_CLOUD_BUBBLES},
    {0xFB4, OW_FX_CHIP, 0},   {0xFB9, OW_FX_CHIP, 1},   {0xFBE, OW_FX_CHIP, 2},   {0xFC3, OW_FX_CHIP, 3},
    {0xFBA, OW_FX_CHIP, 4},   {0xFB5, OW_FX_CHIP, 5},
    {0x8A2, OW_FX_FLARE, 0},  {0x7E4, OW_FX_FLARE, 1},  {0x8CC, OW_FX_FLARE, 2},  {0x898, OW_FX_FLARE, 3},
    {0x7D0, OW_FX_BEAM, 0},   {0x7D1, OW_FX_BEAM, 1},   {0x7D2, OW_FX_BEAM, 2},   {0x8AC, OW_FX_BEAM, 3},
    {0x898, OW_FX_BEAM, 4},   {0x7E3, OW_FX_BEAM, 5},   {0x7EE, OW_FX_BEAM, 6},
    {0x92E, OW_FX_BOLT, 0},   {0xC13, OW_FX_BOLT, 1},   {0x834, OW_FX_RIBBON, 0}, {0x835, OW_FX_RIBBON, 1},
    {2500, OW_FX_ITEM, 0},    {2510, OW_FX_ITEM, 1},    {2520, OW_FX_ITEM, 2},    {2530, OW_FX_ITEM, 3},
    {2600, OW_FX_ITEM, 4},    {2610, OW_FX_ITEM, 5},    {2501, OW_FX_ITEM, 6},    {2502, OW_FX_ITEM, 6},
    {2511, OW_FX_ITEM, 6},    {2512, OW_FX_ITEM, 6},    {2540, OW_FX_ITEM, 6},    {2550, OW_FX_ITEM, 6},
    {2620, OW_FX_ITEM, 6},    {2630, OW_FX_ITEM, 6},    {2640, OW_FX_ITEM, 6},    {2700, OW_FX_ITEM, 6},
    {2701, OW_FX_ITEM, 6},    {2710, OW_FX_ITEM, 6},    {2720, OW_FX_ITEM, 6},    {2730, OW_FX_ITEM, 6}
};

/* and which ones are what shots look like (0x437D1C) */
static const struct {
    uint16_t number;
    uint8_t  model;
} SHOTS[] = {{0x7DA, 0}, {0x7E2, 1}, {0x7DC, 2},  {0x7DB, 3},  {0x80D, 4},  {0x7D3, 5},  {0x802, 6},  {0x804, 7},
             {0x805, 8}, {0x80F, 9}, {0x80C, 10}, {0x80C, 11}, {0x8DE, 12}, {0x8E8, 13}, {0x8D4, 14}, {0xAF1, 15},
             {0x807, 16}, {0x91A, 17}, {0x8FC, 18}, {0x8CA, 19}, {0x8CD, 20}};

static const uint16_t MARKS[OW_FX_MARKS] = {0xC08, 0xC09, 0xC0A, 0xBE2};

/* There is no room for more pictures than that. */
static const uint8_t ROOM[OW_FX_ALBUMS] = {240, 32, 24, 24, 16, 32, 240};

static uint32_t fx_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* 0x4D3914: every polygon of the model is a picture. Its corners say which
 * part of the texture that is, and with three the last word is the texture. */
static int fx_picture_read(const ow_dpc_scene *level, uint32_t poly, ow_fx_picture *out)
{
    const uint8_t *raw = level->raw_data, *uv;
    uint32_t at;
    if (level->raw_size - poly < 0x18u) return 0;
    at = poly + 0x18u + (fx_u32(raw + poly + 0x10u) >> 28 & 7u) * 4u;
    if (at > level->raw_size || level->raw_size - at < 0x12u) return 0;
    uv = raw + at;
    out->part[0] = uv[0];
    out->part[1] = uv[2];
    out->part[2] = (uint8_t)(uv[8] - uv[0x0C]);
    out->part[3] = (uint8_t)(uv[0x0A] - uv[6]);
    uv += (raw[poly] & 0x7Fu) == 3u ? 0x0C : 0x10;
    out->texture = (uint16_t)(uv[0] | uv[1] << 8);
    return 1;
}

typedef struct fx_opening {
    ow_effects         *fx;
    const ow_dpc_scene *level;
} fx_opening;

static void fx_number(void *user, int32_t id, uint32_t node, const int32_t pos[3], uint32_t group)
{
    const fx_opening *o = user;
    const uint8_t *raw = o->level->raw_data;
    uint32_t count, poly, n;
    size_t i;
    (void)pos;
    (void)group;
    for (i = 0u; i < sizeof SHOTS / sizeof SHOTS[0]; i++)
        if (SHOTS[i].number == id) o->fx->models[SHOTS[i].model] = node;
    for (i = 0u; i < OW_FX_MARKS; i++) {
        ow_fx_mark *m = &o->fx->marks[i];
        if (MARKS[i] != id || m->node != OW_FX_NOWHERE) continue;
        m->node  = node;
        m->shown = i != OW_MARK_LOST;
        o->fx->found[o->fx->found_count++] = (uint8_t)i;
    }
    if (raw[node] != 0u || o->level->raw_size - node < 0x14u) return; /* a mesh */
    for (i = 0u; i < sizeof WHAT / sizeof WHAT[0]; i++) {
        ow_fx_album *a = &o->fx->albums[WHAT[i].album];
        if (WHAT[i].number != id) continue;
        count = WHAT[i].album == OW_FX_ITEM ? 1u : fx_u32(raw + node + 0x10u);
        if (count >= (uint32_t)(ROOM[WHAT[i].album] - a->used) ||
            !ow_dpc_walk_ptr(o->level, fx_u32(raw + node + 0x0Cu), 4u, &poly))
            continue;
        a->first[WHAT[i].row] = (uint8_t)a->used;
        a->count[WHAT[i].row] = 0u;
        for (n = 0u; n < count && fx_picture_read(o->level, poly, &a->pictures[a->used]); n++) {
            a->count[WHAT[i].row]++;
            a->used++;
            poly += raw[poly + 2u] * 4u;
            if (poly >= o->level->raw_size) break;
        }
    }
}

void ow_effects_open(ow_effects *fx, const ow_dpc_scene *level)
{
    fx_opening o;
    int i;
    memset(fx, 0, sizeof *fx);
    fx->lantern = -1;
    for (i = 0; i < OW_FX_CLOUDS; i++) fx->clouds[i].lamp = -1;
    for (i = 0; i < OW_FX_MODELS; i++) fx->models[i] = OW_FX_NOWHERE;
    for (i = 0; i < OW_FX_MARKS; i++) fx->marks[i].node = OW_FX_NOWHERE;
    o.fx = fx;
    o.level = level;
    if (level != NULL && level->raw_data != NULL) (void)ow_dpc_walk_level(level, fx_number, &o);
}

int32_t ow_fx_pictures(const ow_effects *fx, ow_fx_album_id album, int32_t row)
{
    return row >= 0 && row < OW_FX_ROWS ? fx->albums[album].count[row] : 0;
}

const ow_fx_picture *ow_fx_picture_of(const ow_effects *fx, ow_fx_album_id album, int32_t row, int32_t number)
{
    const ow_fx_album *a = &fx->albums[album];
    const int32_t at = ow_fx_pictures(fx, album, row) > 0 ? a->first[row] + number : -1;
    return at >= 0 && at < OW_FX_PICTURES ? &a->pictures[at] : NULL;
}

void ow_fx_mark_put(ow_effects *fx, ow_fx_mark_id mark, const int32_t pos[3])
{
    ow_fx_mark *m;
    if (fx == NULL) return;
    m = &fx->marks[mark];
    memcpy(m->at, pos, sizeof m->at);
    m->shown = m->begins = 1u;
}

/* ---- lights --------------------------------------------------------------- */

int32_t ow_fx_lamp_new(ow_effects *fx, const int32_t pos[3], int32_t reach, int32_t bright)
{
    int32_t i;
    for (i = 0; i < OW_FX_LAMPS; i++) {
        ow_fx_lamp *l = &fx->lamps[i];
        if (l->on) continue;
        l->on = 1u;
        l->bounded = 0u;
        l->reach = reach;
        memcpy(l->pos, pos, sizeof l->pos);
        ow_fx_lamp_set(fx, i, bright);
        return i;
    }
    return -1;
}

void ow_fx_lamp_set(ow_effects *fx, int32_t lamp, int32_t bright)
{
    if (lamp >= 0) fx->lamps[lamp].level = (bright - (bright & 1)) / 2;
}

void ow_fx_lamp_move(ow_effects *fx, int32_t lamp, const int32_t pos[3])
{
    if (lamp >= 0) memcpy(fx->lamps[lamp].pos, pos, sizeof fx->lamps[lamp].pos);
}

void ow_fx_lamp_free(ow_effects *fx, int32_t lamp)
{
    if (lamp >= 0) fx->lamps[lamp].on = fx->lamps[lamp].bounded = 0u;
}

static ow_tiles_lamp fx_shine(const ow_fx_lamp *l)
{
    const double part = l->reach != 0 ? 1.0 / l->reach : 0.0;
    ow_tiles_lamp s;
    s.reach = (float)l->reach;
    s.bright = (float)(l->level * 256.0);
    s.weaker = (float)(part * part);
    return s;
}

void ow_fx_lamps_shine(const ow_effects *fx, ow_scene *scene)
{
    int i;
    scene->frame.lit = (uint8_t)fx->lit;
    for (i = 0; i < OW_FX_LAMPS; i++) {
        const ow_fx_lamp *l = &fx->lamps[i];
        ow_mesh_lamp *m = &scene->frame.lamps[i];
        m->on = l->on && l->level > 0 && l->seen;
        m->bounded = l->bounded;
        memcpy(m->at, l->at, sizeof m->at);
        m->shine = fx_shine(l);
    }
}

void ow_fx_lamps_look(ow_effects *fx, ow_scene *scene)
{
    int i;
    fx->lit = 0;
    for (i = 0; i < OW_FX_LAMPS; i++) {
        ow_fx_lamp *l = &fx->lamps[i];
        float sum;
        scene->frame.lamps[i].shine = fx_shine(l);
        l->seen = 1;
        if (!l->on) continue;
        ow_mesh_place(&scene->frame, l->pos, l->at);
        sum = (float)((double)l->at[2] + (double)l->reach);
        l->seen = !(sum < 0.0f || fabsf(l->at[0]) > sum || fabsf(l->at[1]) > sum);
        if (l->seen) fx->lit = 1;
    }
}

/* ---- clouds --------------------------------------------------------------- */

ow_fx_cloud *ow_fx_cloud_new(ow_effects *fx, const int32_t pos[3], int32_t size, int32_t kind)
{
    int i;
    if (fx == NULL || ow_fx_pictures(fx, OW_FX_CLOUD, kind) == 0) return NULL;
    for (i = 0; i < OW_FX_CLOUDS; i++) {
        ow_fx_cloud *c = &fx->clouds[i];
        if (c->on) continue;
        c->on = 1u;
        c->kind = (uint8_t)kind;
        c->picture = c->waited = 0u;
        c->again = kind == OW_CLOUD_SMOKE || kind == OW_CLOUD_FLAMES ? 6u : kind == OW_CLOUD_BUBBLES ? 4u : 0u;
        c->size = (uint16_t)size;
        c->grows = 0;
        memcpy(c->pos, pos, sizeof c->pos);
        memset(c->vel, 0, sizeof c->vel);
        return c;
    }
    return NULL;
}

void ow_fx_cloud_up(ow_effects *fx, const int32_t pos[3], int32_t up, int32_t size, int32_t kind)
{
    ow_fx_cloud *c = ow_fx_cloud_new(fx, pos, size, kind);
    if (c != NULL) c->vel[2] = up;
}

ow_fx_cloud *ow_fx_burst(ow_effects *fx, const int32_t pos[3], int32_t size, int32_t kind, int32_t bright)
{
    ow_fx_cloud *c = ow_fx_cloud_new(fx, pos, size, kind);
    if (c != NULL) c->lamp = ow_fx_lamp_new(fx, pos, size / 8, bright);
    return c;
}

/* The light gets weaker with every picture, and is gone soon after the third. */
static void fx_cloud_dims(ow_effects *fx, ow_fx_cloud *c)
{
    const int32_t level = c->lamp >= 0 ? fx->lamps[c->lamp].level : 0;
    if (c->picture < 3u) {
        if (level < 30) ow_fx_lamp_set(fx, c->lamp, level + 2);
    } else if (level > 14) {
        ow_fx_lamp_set(fx, c->lamp, level - 2);
    } else {
        ow_fx_lamp_free(fx, c->lamp);
        c->lamp = -1;
    }
}

void ow_fx_clouds_step(ow_effects *fx, int32_t ticks)
{
    int i, k;
    for (i = 0; i < OW_FX_CLOUDS; i++) {
        ow_fx_cloud *c = &fx->clouds[i];
        if (!c->on) continue;
        c->waited = (uint8_t)(c->waited + ticks);
        if (c->waited > TICKS) {
            c->waited = (uint8_t)(c->waited - TICKS >= TICKS - 1 ? TICKS - 1 : c->waited - TICKS);
            c->picture++;
            c->size = (uint16_t)(c->size + c->grows);
            fx_cloud_dims(fx, c);
            if (c->picture >= ow_fx_pictures(fx, OW_FX_CLOUD, c->kind)) {
                if (c->again > 0u) {
                    c->picture = 0u;
                    c->again--;
                } else {
                    ow_fx_lamp_free(fx, c->lamp);
                    c->on = 0u;
                }
            }
        }
        for (k = 0; k < 3; k++)
            c->pos[k] = (int32_t)((uint32_t)c->pos[k] + (uint32_t)((int32_t)((uint32_t)c->vel[k] * (uint32_t)ticks) / 2));
    }
}

/* ---- what there is to see ------------------------------------------------- */

void ow_fx_show(const ow_effects *fx, ow_scene *scene, ow_fx_album_id album, int32_t row, int32_t number,
                ow_mesh_sprite *sprite)
{
    const ow_fx_picture *p = ow_fx_picture_of(fx, album, row, number);
    sprite->texture = p != NULL ? p->texture & 0x1FF : -1; /* without one it is black */
    sprite->through = album == OW_FX_CLOUD || album == OW_FX_FLARE || album == OW_FX_RIBBON; /* 0x4D4B30 */
    sprite->mode = p != NULL ? (uint8_t)(p->texture >> 12 & 3) : OW_HARD_SOLID;
    if (p != NULL) memcpy(sprite->part, p->part, sizeof sprite->part);
    ow_scene_sprite(scene, sprite);
}

void ow_fx_clouds_show(const ow_effects *fx, ow_scene *scene)
{
    int i;
    for (i = 0; i < OW_FX_CLOUDS; i++) {
        const ow_fx_cloud *c = &fx->clouds[i];
        ow_mesh_sprite s;
        if (!c->on) continue;
        memset(&s, 0, sizeof s);
        memcpy(s.at, c->pos, sizeof s.at);
        memcpy(s.to, c->pos, sizeof s.to);
        s.wide = s.high = c->size;
        if (c->kind == OW_CLOUD_FLAMES) {
            s.beam = 1u;
            s.first = 2u;
            s.to[2] = (int32_t)((uint32_t)s.to[2] + c->size);
        }
        ow_fx_show(fx, scene, OW_FX_CLOUD, c->kind, c->picture, &s);
    }
}
