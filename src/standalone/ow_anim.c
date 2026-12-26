/* OpenOutwars: the parts of a model that move by themselves, and the look that
 * keeps them going. See ow_anim.h for the original's routines; src/hook/render.c
 * has them transcribed one by one. */
#include "standalone/ow_anim.h"

#include "standalone/ow_collide.h"
#include "standalone/ow_dpc_walk.h"
#include "standalone/ow_hy_rules.h"
#include "standalone/ow_unit_setup.h"

#include <stdlib.h>
#include <string.h>

#define NONE     0xFFFFFFFFu
#define AN_DEPTH 64 /* no file of the game needs half of it */
#define AN_HOPS  16 /* commands from node to node. The original goes on for ever. */
#define AN_NODES 0x10000 /* in one look. In a broken file many ways could lead to the same node. */

/* The kinds of nodes: a mesh, and those that have children */
enum { MESH = 0, GROUP = 1, DETAIL = 2, MOVES = 3, SHIFT = 4, TURN = 5, SWITCH = 9, ZONE = 11, SCALE = 12, TERRAIN = 15 };

/* and what each of these has before the pointers to them, in bytes */
static const uint8_t HEAD[TERRAIN + 1] = {
    [GROUP] = 0x18, [DETAIL] = 0x14, [MOVES] = 0x20, [SHIFT] = 0x14, [TURN] = 0x38, [SWITCH] = 0x10, [ZONE] = 8,
    [SCALE] = 8, [TERRAIN] = 0x0C
};

/* ---- numbers -------------------------------------------------------------- */

static int32_t an_add(int32_t a, int32_t b) { return (int32_t)((uint32_t)a + (uint32_t)b); }

static int32_t an_sub(int32_t a, int32_t b) { return (int32_t)((uint32_t)a - (uint32_t)b); }

static int32_t an_shl(int32_t v, int32_t by) { return (int32_t)((uint32_t)v << ((uint32_t)by & 31u)); }

static int32_t an_sar(int32_t v, int32_t by)
{
    const uint32_t s = (uint32_t)by & 31u, u = (uint32_t)v;
    return (int32_t)(v < 0 && s != 0u ? u >> s | ~0u << (32u - s) : u >> s);
}

static uint32_t an_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static int32_t an_i32(const uint8_t *p) { return (int32_t)an_u32(p); }

static int32_t an_u16(const uint8_t *p) { return p[0] | p[1] << 8; }

static void an_put16(uint8_t *p, int32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)((uint32_t)v >> 8);
}

static void an_put32(uint8_t *p, int32_t v)
{
    an_put16(p, v);
    an_put16(p + 2, (int32_t)((uint32_t)v >> 16));
}

/* 0x4C5AA0: a times b */
static void an_product(const int32_t a[9], const int32_t b[9], int32_t out[9])
{
    int row, column, k;
    for (row = 0; row < 9; row += 3)
        for (column = 0; column < 3; column++) {
            uint32_t sum = 0u;
            for (k = 0; k < 3; k++) sum += (uint32_t)a[row + k] * (uint32_t)b[k * 3 + column];
            out[row + column] = an_sar((int32_t)sum, 12);
        }
}

/* ---- the file ------------------------------------------------------------- */

/* So many bytes of a node, or NULL when the file ends before them */
static uint8_t *an_bytes(const ow_anim_model *m, uint32_t node, size_t count)
{
    const size_t size = m->scene->raw_size;
    return node < size && size - node >= count ? m->raw + node : NULL;
}

/* Where a pointer in the file leads, or NONE */
static uint32_t an_follow(const ow_anim_model *m, uint32_t at)
{
    const uint8_t *p = an_bytes(m, at, 4u);
    uint32_t to = p != NULL ? an_u32(p) : 0u;
    if (to == 0u || to < m->scene->raw_base) return NONE;
    to = (to - m->scene->raw_base) & ~3u;
    return an_bytes(m, to, 4u) != NULL ? to : NONE;
}

/* How many children a node has: none when the file ends in it */
static uint32_t an_children(const ow_anim_model *m, uint32_t node)
{
    const uint8_t *n = an_bytes(m, node, 4u);
    uint32_t count = 0u;
    if (n == NULL || n[0] > TERRAIN || HEAD[n[0]] == 0u || an_bytes(m, node, HEAD[n[0]]) == NULL) return 0u;
    switch (n[0]) {
    case GROUP:  count = n[0x14]; break;
    case DETAIL: count = an_u32(n + 0x10); break;
    case MOVES:  count = n[0x0B]; break;
    case SHIFT:  count = n[0x12]; break;
    case TURN:   count = n[0x36]; break;
    case SWITCH: count = n[6]; break;
    case ZONE:   count = 2u; break; /* for who is outside of it, and for who is in it */
    case SCALE:  count = (uint32_t)an_u16(n + 6); break;
    case TERRAIN: count = n[0x0A]; break;
    default:     break;
    }
    return count <= 0xFFFFu && an_bytes(m, node, HEAD[n[0]] + (size_t)count * 4u) != NULL ? count : 0u;
}

static uint32_t an_child(const ow_anim_model *m, uint32_t node, uint32_t i)
{
    const uint32_t at = an_follow(m, node + HEAD[m->raw[node]] + i * 4u);
    return at != NONE && m->raw[node] == DETAIL ? an_follow(m, at + 8u) : at;
}

static int an_marked(const uint8_t *bits, uint32_t node) { return bits[node >> 5] >> (node >> 2 & 7u) & 1; }

static void an_mark(uint8_t *bits, uint32_t node) { bits[node >> 5] |= (uint8_t)(1u << (node >> 2 & 7u)); }

/* Marks every node from which there is a way to a part that moves, and returns
 * whether there is one from here. */
static int an_find_ways(ow_anim_model *m, uint32_t node, uint8_t *seen, int depth)
{
    uint32_t count, i;
    int found, part;
    if (node == NONE || depth == AN_DEPTH) return 0;
    if (an_marked(seen, node)) return an_marked(m->ways, node);
    an_mark(seen, node);
    count = an_children(m, node);
    found = count > 0u && m->raw[node] == MOVES;
    if (found) {
        if (m->raw[node + 0x0Au] == 1u) m->raw[node + 0x0Du] = 1u; /* 0x4DFFC9 */
        if (m->raw[node + 0x12u] == 1u && m->restless_count < OW_ANIM_RESTLESS)
            m->restless[m->restless_count++] = node; /* 0x4DF970 */
    }
    part = an_u16(m->raw + node + 2u) - an_u16(m->raw + m->scene->root_offset + 2u);
    if (part > 0 && part < OW_ANIM_PARTS) m->parts[part] = node; /* 0x442B00 */
    for (i = count; i-- > 0u;) found |= an_find_ways(m, an_child(m, node, i), seen, depth + 1);
    if (found) an_mark(m->ways, node);
    return found;
}

/* Takes the file apart. Returns whether anything in it moves. */
static int an_open(ow_anim_model *m, const ow_dpc_scene *scene, uint8_t *raw)
{
    const size_t bits = scene->raw_size / 32u + 1u;
    uint8_t *seen = calloc(1u, bits);
    uint32_t roots, count, i;
    int found = 0;
    m->scene = scene;
    m->raw = raw;
    m->mesh.raw = raw;
    m->mesh.size = (uint32_t)scene->raw_size;
    m->mesh.base = scene->raw_base;
    m->mesh.textures = -1;
    m->ways = calloc(1u, bits);
    if (seen != NULL && m->ways != NULL && an_bytes(m, scene->root_offset, 4u) != NULL && an_bytes(m, 0u, 0x18u) != NULL) {
        found = an_find_ways(m, scene->root_offset, seen, 0);
        roots = an_follow(m, 0x14u);
        count = roots != NONE ? an_u32(raw + roots) : 0u;
        for (i = 0u; i < count && an_bytes(m, roots + 4u + i * 4u, 4u) != NULL; i++)
            found |= an_find_ways(m, an_follow(m, roots + 4u + i * 4u), seen, 0);
    }
    free(seen);
    return found;
}

/* 0x415540: a suit's joints have its own number, and say which they are. Of two
 * for the same the walk's last one counts. */
static void an_joint(void *user, int32_t id, uint32_t node, const int32_t pos[3], uint32_t group)
{
    ow_anim_model *m = user;
    uint32_t joint;
    (void)pos;
    (void)group;
    if (id != an_u16(m->raw + m->scene->root_offset + 2u) || m->raw[node] != TURN || an_bytes(m, node, 0x38u) == NULL)
        return;
    joint = (uint32_t)an_u16(m->raw + node + 0x34u);
    if (joint - 1u < OW_ANIM_JOINTS) m->joints[joint - 1u] = node;
}

int ow_anim_model_open(ow_anim_model *model, const ow_dpc_scene *scene)
{
    uint8_t *raw;
    memset(model, 0, sizeof *model);
    if (scene == NULL || scene->raw_data == NULL || (raw = malloc(scene->raw_size)) == NULL) return 0;
    memcpy(raw, scene->raw_data, scene->raw_size);
    (void)an_open(model, scene, raw);
    (void)ow_dpc_walk_level(scene, an_joint, model);
    return 1;
}

int ow_anim_level_open(ow_anim_model *model, ow_dpc_scene *level)
{
    memset(model, 0, sizeof *model);
    if (level == NULL || level->raw_data == NULL) return 0;
    model->level = level;
    return an_open(model, level, level->raw_data);
}

void ow_anim_model_close(ow_anim_model *model)
{
    if (model->level == NULL) free(model->raw);
    free(model->ways);
    memset(model, 0, sizeof *model);
}

/* ---- what shows what ------------------------------------------------------ */

static void an_show(ow_anim_model *m, uint32_t node, int32_t picture)
{
    m->raw[node + 7u] = (uint8_t)picture;
    if (m->level != NULL) ow_dpc_set_node_switch_state(m->level, node, (uint8_t)picture);
}

void ow_anim_model_show(ow_anim_model *model, int part, int32_t picture)
{
    const uint32_t node = model->raw != NULL ? model->parts[part] : 0u;
    if (node != 0u && model->raw[node] == SWITCH && picture >= 0 && (uint32_t)picture < an_children(model, node))
        an_show(model, node, picture);
}

/* A queen has two guns in different stages of her shell and a head
 * which sinks after the burst. Use the file's own height every time.
 * Only the model's private copy moves, once per update or capture. */
void ow_anim_model_queen(ow_anim_model *model, const ow_hy_queens *state)
{
    static const int parts[] = {3, 6, 8};
    int i;
    if (model->raw == NULL || model->scene == NULL || model->scene->raw_data == NULL) return;
    for (i = 0; i < 3; i++) {
        const int part = parts[i];
        const uint32_t node = model->parts[part];
        uint8_t *n = an_bytes(model, node, 0x34u);
        if (node == 0u || n == NULL || n[0] != TURN) continue;
        if ((state->turned & (1u << part)) != 0u) {
            int32_t mat[9];
            int k;
            ow_col_angles_to_matrix(state->angles[part], mat);
            for (k = 0; k < 9; k++) an_put32(n + 4 + k * 4, mat[k]);
        }
        if (part == 6) {
            const int32_t base = an_i32(model->scene->raw_data + node + 0x30u);
            an_put32(n + 0x30, an_add(base, state->sunk));
        }
    }
}

void ow_anim_model_pose(ow_anim_model *model, const int16_t pos[3], const int16_t turned[OW_ANIM_JOINTS][3])
{
    int i, k;
    for (i = 0; i < OW_ANIM_JOINTS && model->raw != NULL; i++) {
        uint8_t *n = model->raw + model->joints[i];
        int32_t mat[9];
        if (model->joints[i] == 0u) continue;
        ow_col_angles_to_matrix(turned[i], mat);
        for (k = 0; k < 9; k++) an_put32(n + 4 + k * 4, mat[k]);
        for (k = 0; k < 3 && i == 0; k++) an_put32(n + 0x28 + k * 4, pos[k]);
    }
}

int ow_anim_model_frame(const ow_anim_model *model, int part, int32_t picture)
{
    uint32_t node = model->raw != NULL ? model->parts[part] : 0u;
    if (node == 0u || model->raw[node] != SWITCH || (uint32_t)picture >= an_children(model, node)) return 0;
    node = an_child(model, node, (uint32_t)picture);
    return node != NONE && model->raw[node] == MOVES && an_children(model, node) > 0u ? model->raw[node + 0x0Cu] : 0;
}

/* ---- time ----------------------------------------------------------------- */

void ow_anim_next_frame(ow_anim_clock *clock, int32_t ticks)
{
    clock->other = clock->mark;
    clock->mark = (int)(clock->frames++ & 1u);
    clock->ticks = ticks;
}

/* 0x4DF154: how long it stays as it is, on the first picture or on any other */
static void an_rest(uint8_t *n, int first, uint32_t *seed)
{
    const int32_t low = an_u16(n + (first ? 0x18 : 0x14)), high = an_u16(n + (first ? 0x1A : 0x16));
    an_put16(n + 6, high - low <= 1 ? low : low + ow_unit_rand(seed) % (high + 1 - low));
}

static void an_command(ow_anim_model *m, uint32_t node, uint32_t command, ow_anim_clock *clock, int hops);

/* On one picture it has a command for another node. */
static void an_tell(ow_anim_model *m, uint32_t node, ow_anim_clock *clock, int hops)
{
    const uint8_t *n = m->raw + node;
    if (n[5] == n[0x0C]) an_command(m, an_follow(m, node + 0x1Cu), n[0x13], clock, hops);
}

/* Its time goes on, and when it is over it shows the next picture. */
static void an_advance(ow_anim_model *m, uint32_t node, ow_anim_clock *clock, int hops)
{
    uint8_t *n = m->raw + node;
    const int32_t waited = (an_u16(n + 0x0E) + clock->ticks) & 0xFFFF;
    const int32_t others = n[0x0B] - 1;
    int32_t draw, weight;
    if (n[0x0A] > 3u) return;
    an_put16(n + 0x0E, waited);
    if (waited <= an_u16(n + 6)) return;
    switch (n[0x0A]) {
    case 0: /* 0x4DEF30: one after the other */
        if (n[0x0C] == 0u) an_rest(n, 0, clock->seed);
        if (++n[0x0C] > n[9]) n[0x0C] = n[8];
        an_tell(m, node, clock, hops);
        if (n[0x0C] == 0u) an_rest(n, 1, clock->seed);
        an_put16(n + 0x0E, 0);
        break;
    case 1: /* 0x4DEFB0: there and back */
        if (n[0x0C] == 0u) an_rest(n, 0, clock->seed);
        n[0x0C] = (uint8_t)(n[0x0C] + n[0x0D]);
        if (n[0x0C] == 0u) an_rest(n, 1, clock->seed);
        if (n[0x0C] == n[9])
            n[0x0D] = 0xFFu;
        else if (n[0x0C] == n[8])
            n[0x0D] = 1u;
        an_tell(m, node, clock, hops);
        an_put16(n + 0x0E, 0);
        break;
    case 2: /* 0x4DF040: any but the last */
        draw = ow_unit_rand(clock->seed);
        n[0x0C] = (uint8_t)(others > 0 ? draw % others : 0);
        an_rest(n, n[0x0C] == 0u, clock->seed);
        an_tell(m, node, clock, hops);
        an_put16(n + 0x0E, 0);
        break;
    default: /* 0x4DF0B4: any but the first, the earlier ones more often, and from now on in each frame */
        draw = ow_unit_rand(clock->seed);
        n[0x0C] = 0u;
        if (others > 0) draw %= others * (others + 1) / 2;
        for (weight = others; weight > 0; draw -= weight--) {
            n[0x0C]++;
            if (draw < weight) break;
        }
        an_tell(m, node, clock, hops);
        break;
    }
}

/* 0x4DF204 */
static void an_command(ow_anim_model *m, uint32_t node, uint32_t command, ow_anim_clock *clock, int hops)
{
    for (; node != NONE && an_children(m, node) > 0u && hops > 0; hops--) {
        uint8_t *n = m->raw + node;
        if (n[0] == MOVES) {
            if (command == 1u) { /* its time is over */
                an_put16(n + 0x0E, an_u16(n + 6) + 1);
                an_advance(m, node, clock, hops - 1);
                return;
            }
            if (command == 0u || command == 2u) {
                n[0x0C] = (uint8_t)(command != 0u ? n[0x0B] - 1 : 0);
                an_put16(n + 0x0E, 0);
            }
            if (n[5] != n[0x0C]) return;
            command = n[0x13];
            node = an_follow(m, node + 0x1Cu);
        } else if (n[0] == SWITCH) {
            if (command == 0u)
                an_show(m, node, 0);
            else if (command == 1u)
                an_show(m, node, n[7] + 1 < n[6] ? n[7] + 1 : 0);
            else if (command == 2u)
                an_show(m, node, n[6] - 1);
            if (n[9] != n[7]) return;
            command = n[8];
            node = an_follow(m, node + 0x0Cu);
        } else {
            return;
        }
    }
}

void ow_anim_command(ow_anim_model *model, uint32_t node, uint32_t command, ow_anim_clock *clock)
{
    if (model->raw != NULL) an_command(model, node, command, clock, AN_HOPS);
}

void ow_anim_show(ow_anim_model *model, uint32_t node, int32_t picture, ow_anim_clock *clock)
{
    if (model->raw == NULL || picture < 0 || (uint32_t)picture >= an_children(model, node) || model->raw[node] != SWITCH)
        return;
    an_show(model, node, picture);
    if (model->raw[node + 7u] == model->raw[node + 9u])
        an_command(model, an_follow(model, node + 0x0Cu), model->raw[node + 8u], clock, AN_HOPS);
}

void ow_anim_zone(ow_anim_model *model, uint32_t zone, ow_anim_clock *clock)
{
    const uint8_t *n = model->raw != NULL ? an_bytes(model, zone, 0x10u) : NULL;
    if (n != NULL && n[0] == 13u) an_command(model, an_follow(model, zone + 8u), n[6], clock, AN_HOPS);
}

/* ---- the look ------------------------------------------------------------- */

void ow_anim_look(ow_anim_view *view, const int32_t from[3], const int32_t turned[9], int32_t range, ow_scene *scene)
{
    /* What the picture takes in, 640 dots by 404: 70 degrees across, and 47 up
     * and down (0x4E0D04). Here are the cosine and the sine of half of each. */
    static const int32_t SIDE[9] = {-3355, 3355, 0, 2349, 2349, 0xFFF, 0, 0, 0};
    static const int32_t HEIGHT[9] = {0, 0, 0, 1633, 1633, -0xFFF, -3756, 3756, 0};
    static const ow_mesh_owner NOBODY = {{0, 0, 0}, 0, 0, 0, 0, 0};
    int32_t back[9];
    int i;
    for (i = 0; i < 9; i++) back[i] = turned[i % 3 * 3 + i / 3];
    memset(view, 0, sizeof *view);
    for (i = 0; i < 3; i++) view->at[i] = an_sub(0, from[i]);
    an_product(back, SIDE, view->side);
    an_product(back, HEIGHT, view->height);
    view->range = range;
    view->scene = scene;
    if (scene == NULL) return;
    ow_scene_begin(scene, from, turned);
    view->turn = ow_scene_owner(scene, &NOBODY, NULL);
}

void ow_anim_look_at(const ow_anim_view *view, const int32_t pos[3], const int32_t mat[9], const ow_mesh_owner *who,
                     ow_anim_view *his)
{
    int32_t from[3];
    int i;
    for (i = 0; i < 3; i++) from[i] = an_add(view->at[i], pos[i]);
    ow_col_mat3_mul_vec(mat, from, his->at);
    an_product(mat, view->side, his->side);
    an_product(mat, view->height, his->height);
    his->range = view->range;
    his->all = view->all;
    his->rough = 0;
    his->scene = who != NULL ? view->scene : NULL;
    his->turn = his->scene != NULL ? ow_scene_owner(his->scene, who, mat) : 0;
}

typedef struct an_look {
    ow_anim_model *model;
    ow_anim_clock *clock;
    ow_scene      *scene;
    ow_anim_pieces *pieces;
    int32_t        range;
    int            all, rough;
    int32_t        nodes; /* so many more, and that is enough */
} an_look;

/* On the way: where the scene is from the eye now, in units that get smaller
 * with the shift, and the planes as a turned part has them */
typedef struct an_place {
    int32_t        at[3];
    int32_t        shift;
    const int32_t *side, *height;
    int32_t        turn; /* the scene's number for it */
} an_place;

/* 0x4DE950: whether a sphere is in view, at least a little */
static int an_visible(const an_look *look, const an_place *place, const uint8_t *sphere)
{
    const int32_t edge = an_sub(0, an_i32(sphere + 12));
    int32_t middle[3], d[3];
    int i;
    for (i = 0; i < 3; i++) middle[i] = an_add(place->at[i], an_i32(sphere + i * 4));
    ow_col_mat3_mul_vec_t(place->side, middle, d);
    if (d[0] < edge || d[1] < edge || d[2] < edge) return 0;
    ow_col_mat3_mul_vec_t(place->height, middle, d);
    return d[0] >= edge && d[1] >= edge && d[2] >= an_sub(edge, an_shl(look->range, place->shift));
}

/* Which of its children a node shows from this far away. Returns their number
 * when it is none. */
static uint32_t an_detail(const an_look *look, uint32_t node, const an_place *place, uint32_t count)
{
    const ow_anim_model *m = look->model;
    int32_t middle[3];
    uint32_t far, i;
    if (look->all) return 0u;
    for (i = 0u; i < 3u; i++) middle[i] = an_i32(m->raw + node + 4u + i * 4u);
    /* 0x52D21C is 2248 at both lower settings. The distance used to
     * reject an entire branch of the hierarchy keeps its own range. */
    far = ow_dpc_eval_lod_metric(place->at, middle, place->shift,
                                 look->scene && look->scene->frame.reduction ? 2248 : 4095, look->rough);
    for (i = 0u; i < count; i++) {
        const uint32_t record = an_follow(m, node + HEAD[DETAIL] + i * 4u);
        const uint8_t *r = record != NONE ? an_bytes(m, record, 8u) : NULL;
        if (r != NULL && far >= an_u32(r + 4) && far < an_u32(r)) break;
    }
    return i;
}

/* Whether the eye is in a volume of three to six planes */
static int an_in_volume(const ow_anim_model *m, uint32_t volume, const int32_t at[3])
{
    const uint8_t *v = volume != NONE ? an_bytes(m, volume, 0x34u) : NULL;
    int32_t eye[3], normals[9], d[3];
    int planes, i, k;
    if (v == NULL || (v[0] > 3u && an_bytes(m, volume, 0x64u) == NULL)) return 0;
    planes = v[0] < 3u ? 3 : v[0] > 6u ? 6 : v[0];
    for (i = 0; i < 3; i++) eye[i] = an_sub(0, at[i]);
    for (k = 0; k < planes; k++) {
        const uint8_t *half = v + (k < 3 ? 4 : 0x34);
        if (k % 3 == 0) {
            for (i = 0; i < 9; i++) normals[i] = an_i32(half + i * 4);
            ow_col_mat3_mul_vec(normals, eye, d);
        }
        if (an_add(an_i32(half + 0x24 + k % 3 * 4), d[k % 3]) <= 0) return 0;
    }
    return 1;
}

static int an_in_zone(const ow_anim_model *m, uint32_t node, const int32_t at[3])
{
    uint32_t i;
    for (i = 0u; i < m->raw[node + 6u]; i++)
        if (an_in_volume(m, an_follow(m, node + 0x10u + i * 4u), at)) return 1;
    return 0;
}

/* It moves on, unless it already has in this frame. */
static void an_move(ow_anim_model *m, uint32_t node, ow_anim_clock *clock)
{
    uint8_t *marks = m->raw + node + 0x10u;
    marks[clock->other] = 0u;
    if (marks[clock->mark] != 0u) return;
    an_advance(m, node, clock, AN_HOPS);
    marks[clock->mark] = 1u;
}

/* 0x4E5960: one more of the meshes of what breaks into pieces, as it is without
 * the turns that it was in. The planes are the matrix here (ow_anim_walk_through). */
static void an_piece(const an_look *look, uint32_t node, const an_place *place)
{
    ow_anim_pieces *p = look->pieces;
    if (p->count == OW_ANIM_PIECES) return;
    p->all[p->count].model = &look->model->mesh;
    p->all[p->count].node  = node;
    p->all[p->count].shift = place->shift;
    ow_col_mat3_mul_vec_t(place->side, place->at, p->all[p->count++].at);
}

/* 0x4DDB1C, all of it for a picture, or else where it leads to something that
 * moves. The last child comes first. */
static void an_visit(an_look *look, uint32_t node, an_place place, int depth)
{
    ow_anim_model *m = look->model;
    int32_t turn[9], side[9], height[9], at[3];
    uint32_t count, i;
    const uint8_t *n;
    if (node == NONE || depth == AN_DEPTH || look->nodes-- <= 0) return;
    if (look->scene == NULL && look->pieces == NULL && !an_marked(m->ways, node)) return;
    n = m->raw + node;
    if (n[0] == MESH) {
        if (an_bytes(m, node, 0x2Cu) == NULL) return;
        if (look->pieces != NULL)
            an_piece(look, node, &place);
        else if (look->scene != NULL && an_visible(look, &place, n + 0x1C))
            ow_scene_mesh(look->scene, &m->mesh, node, place.at, place.shift, place.turn);
        return;
    }
    count = an_children(m, node);
    if (count == 0u) return;
    i = count; /* the only child that is seen, or all of them */
    switch (n[0]) {
    case GROUP:
        if ((n[0x15] & 2u) != 0u) return;
        if ((n[0x15] & 4u) == 0u && !look->all && !an_visible(look, &place, n + 4)) return;
        break;
    case DETAIL:
        i = an_detail(look, node, &place, count);
        break;
    case MOVES:
        if (n[0x12] == 0u && look->clock != NULL) an_move(m, node, look->clock);
        i = n[0x0C];
        break;
    case SHIFT:
        if ((n[0x13] & 2u) != 0u) return;
        for (i = 0u; i < 3u; i++) place.at[i] = an_add(place.at[i], an_i32(n + 4u + i * 4u));
        i = count;
        break;
    case TURN:
        if ((n[0x37] & 2u) != 0u) return;
        for (i = 0u; i < 9u; i++) turn[i] = an_i32(n + 4u + i * 4u);
        for (i = 0u; i < 3u; i++) at[i] = an_add(place.at[i], an_i32(n + 0x28u + i * 4u));
        ow_col_mat3_mul_vec(turn, at, place.at);
        an_product(turn, place.side, side);
        an_product(turn, place.height, height);
        place.side = side;
        place.height = height;
        if (look->scene != NULL) place.turn = ow_scene_turn(look->scene, place.turn, turn);
        i = count;
        break;
    case SWITCH:
        i = n[7];
        break;
    case ZONE:
        if ((n[4] & 2u) != 0u) return;
        i = (uint32_t)an_in_zone(m, node, place.at);
        break;
    case SCALE:
        for (i = 0u; i < 3u; i++)
            place.at[i] = place.shift < an_u16(n + 4) ? an_shl(place.at[i], an_u16(n + 4) - place.shift)
                                                      : an_sar(place.at[i], place.shift - an_u16(n + 4));
        place.shift = an_u16(n + 4);
        i = count;
        break;
    default:
        break;
    }
    if (n[0] == DETAIL || n[0] == MOVES || n[0] == SWITCH || n[0] == ZONE) {
        if (i < count) an_visit(look, an_child(m, node, i), place, depth + 1);
        return;
    }
    while (i-- > 0u) an_visit(look, an_child(m, node, i), place, depth + 1);
}

static void an_walk(ow_anim_model *model, uint32_t root, const ow_anim_view *view, ow_anim_clock *clock,
                    ow_anim_pieces *pieces)
{
    an_look look;
    an_place place;
    if (model->raw == NULL || model->ways == NULL || an_bytes(model, root, 4u) == NULL) return;
    look.model = model;
    look.clock = clock;
    look.scene = view->scene;
    look.pieces = pieces;
    look.range = view->range;
    look.all = view->all;
    look.rough = view->rough;
    look.nodes = AN_NODES;
    memcpy(place.at, view->at, sizeof place.at);
    place.shift = (int32_t)model->scene->root_shift;
    place.side = view->side;
    place.height = view->height;
    place.turn = view->turn;
    an_visit(&look, root, place, 0);
}

void ow_anim_walk(ow_anim_model *model, uint32_t root, const ow_anim_view *view, ow_anim_clock *clock)
{
    an_walk(model, root, view, clock, NULL);
}

void ow_anim_walk_through(ow_anim_model *model, uint32_t root, const int32_t pos[3], ow_anim_clock *clock,
                          ow_anim_pieces *pieces)
{
    static const int32_t EVEN[9] = {0xFFF, 0, 0, 0, 0xFFF, 0, 0, 0, 0xFFF}; /* 0x52CED0 */
    ow_anim_view all, his;
    int32_t at[3];
    int i, moved;
    if (pieces != NULL) pieces->count = 0;
    if (model->raw == NULL || an_bytes(model, root, 4u) == NULL) return;
    moved = model->raw[root] == SHIFT && an_bytes(model, root, 0x10u) != NULL;
    for (i = 0; i < 3; i++) /* a node that is somewhere else itself comes from there */
        at[i] = moved ? an_sub(pos[i], an_i32(model->raw + root + 4 + i * 4)) : pos[i];
    memset(&all, 0, sizeof all);
    all.all = 1;
    memcpy(all.side, EVEN, sizeof all.side);
    ow_anim_look_at(&all, at, EVEN, NULL, &his);
    an_walk(model, root, &his, clock, pieces);
}

void ow_anim_walk_restless(ow_anim_model *model, ow_anim_clock *clock)
{
    uint32_t i;
    for (i = 0u; i < model->restless_count; i++) an_move(model, model->restless[i], clock);
}
