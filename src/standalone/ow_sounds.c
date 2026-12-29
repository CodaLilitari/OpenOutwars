/* OpenOutwars: what is asked of the sounds. See ow_sounds.h. */
#include "standalone/ow_sounds.h"

#include "standalone/ow_ai.h"
#include "standalone/ow_dpc_walk.h"
#include "standalone/ow_marine.h"
#include "standalone/ow_music.h"
#include "standalone/ow_proj_core.h"
#include "standalone/ow_sim.h"
#include "standalone/ow_structures.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

/* ---- the levels ----------------------------------------------------------- */

/* The levels that have sounds of their own, and the numbers of their banks (0x4B63B4). oasis05
 * has passed for oasis04 before that, and oasis04 for oasis07 (0x48B93E). */
enum {
    ANUB01 = 1, ANUB02, ANUB03, ANUB04, ANUB05, DEAD01, DEAD1M, DEAD02, DEAD2M, DEAD03, DEAD04, JUG01, JUG02, JUG03,
    MIK01, OASIS01, OASIS1M, OASIS02, OASIS04, OASIS05, OASIS06, OASIS07, RAG01, RAG02, RAG04, RAG4M, RAG06, LEVELS
};
static const struct {
    char    name[8];
    uint8_t bank;
} levels[LEVELS] = {
    {"", 0},        {"anub01", 11}, {"anub02", 11}, {"anub03", 4},  {"anub04", 28}, {"anub05", 28}, {"dead01", 0},
    {"dead1m", 0},  {"dead02", 9},  {"dead2m", 9},  {"dead03", 24}, {"dead04", 24}, {"jug01", 25},  {"jug02", 28},
    {"jug03", 28},  {"mik01", 0},   {"oasis01", 7}, {"oasis1m", 7}, {"oasis02", 4}, {"oasis04", 9}, {"oasis05", 4},
    {"oasis06", 9}, {"oasis07", 9}, {"rag01", 15},  {"rag02", 16},  {"rag04", 20},  {"rag4m", 20},  {"rag06", 20}
};

static int32_t sound_level(const char *name)
{
    char low[8] = "";
    int32_t i;
    if (name == NULL) return 0;
    for (i = 0; i < 7 && name[i] != '\0'; i++) low[i] = (char)tolower((unsigned char)name[i]);
    if (name[i] != '\0') return 0;
    for (i = LEVELS - 1; i > 0 && strcmp(low, levels[i].name) != 0; i--) {}
    return i;
}

const int32_t *ow_sound_his_place(const ow_sim *sim)
{
    const ow_body_state *b = &sim->player.combat.body;
    return b->carried ? b->carried_to : sim->player.pos;
}

/* ---- sounds --------------------------------------------------------------- */

/* The word and the bit that say whether it has begun, or NULL */
static uint32_t *sound_begun(ow_sounds *s, int32_t id, int32_t who, uint32_t *bit)
{
    const uint32_t w = (uint32_t)(who - OW_SOUND_NOBODY);
    if (id < 0 || id >= OW_SOUNDS || w >= OW_SOUND_WHOS) return NULL;
    *bit = 1u << (w & 31u);
    return &s->begun[id][w >> 5];
}

static void sound_ask(ow_sim *sim, const ow_sim_audio_event *ev)
{
    if (sim->audio_event_count >= OW_SIM_MAX_AUDIO_EVENTS) { /* nobody listens: the oldest goes */
        memmove(&sim->audio_events[0], &sim->audio_events[1],
                (OW_SIM_MAX_AUDIO_EVENTS - 1u) * sizeof sim->audio_events[0]);
        sim->audio_event_count = OW_SIM_MAX_AUDIO_EVENTS - 1u;
        if (sim->sounds.updated > 0u) sim->sounds.updated--;
    }
    sim->audio_events[sim->audio_event_count++] = *ev;
}

/* What sound_play tells the mixer of it (0x4AE6E4 to 0x4AE91A): what the table
 * says, but for a few. How fast it fades stays as it was for 0x77. */
static void sound_mix(ow_sim *sim, ow_sim_audio_event *ev)
{
    ow_sounds *s = &sim->sounds;
    const int32_t id = ev->sfx_id, t = s->ticks;
    int32_t bank, index;
    const ow_sound_info *const sound = ow_sound_look_up(id, &bank, &index);
    if (sound == NULL) return;
    if (ev->op == OW_SOUND_BEGINS && ((id >= 0xA0 && id <= 0xA3) || id == 0x93 || id == 0x94)) s->sting = 1;
    ev->loud    = ev->vol_pct;
    ev->near_by = sound->near_by;
    ev->far     = -1;
    if (id == 0x77) {
        ev->near_by = 1;
        ev->far     = s->level == ANUB05 ? 600 : 1100;
    } else if ((id == 0x22 || id == 0x28 || id == 0x2B) && s->sting && s->level == JUG01) {
        ev->near_by = 0x25F;
        s->fades    = 0.25f;
    } else if (id == 0x52 && ev->who != 1) { /* the jets of others */
        ev->near_by = 0x1F;
        s->fades    = 0.5f;
    } else {
        s->fades = (float)((double)sound->fades / 100.0);
    }
    ev->fades = s->fades;
    if (id == 0x99) { /* it swells and falls */
        const int8_t loud = (int8_t)(t <= 0x7F ? 94 * t / 0x7F + 0x21 : 94 * (0x7F - t) / 0x7F + 0x7F);
        ev->loud = loud > 99 ? 99 : loud < 0 ? 0 : loud;
        if (t >= 0xFF) s->ticks = 0;
    }
    ev->muffled = id == 0x49 && s->level == OASIS02 && ow_sound_his_place(sim)[2] <= -1300;
}

static ow_sim_audio_event sound_request(ow_sim *sim, ow_sound_op op, int32_t id, int32_t who, int32_t volume,
                                        const int32_t pos[3])
{
    ow_sim_audio_event ev;
    memset(&ev, 0, sizeof ev);
    ev.op      = op;
    ev.sfx_id  = id;
    ev.who     = who;
    ev.vol_pct = volume;
    if (pos != NULL) {
        ev.positional = 1;
        memcpy(ev.pos, pos, sizeof ev.pos);
    }
    if (op != OW_SOUND_ENDS) sound_mix(sim, &ev);
    return ev;
}

void ow_sound_left(ow_sim *sim, int32_t who, const int32_t pos[3])
{
    sim->sounds.left.there = 1;
    sim->sounds.left_who   = who;
    memcpy(sim->sounds.left.at, pos, sizeof sim->sounds.left.at);
}

/* Whoever asks now: what has been left is gone after that. */
static void sound_fill_in(ow_sim *sim, int32_t *who, const int32_t **pos, int32_t at[3])
{
    ow_ai_noises(sim);
    if (!sim->sounds.left.there) return;
    sim->sounds.left.there = 0;
    if (*who == OW_SOUND_NOBODY) *who = sim->sounds.left_who;
    if (*pos == NULL) *pos = memcpy(at, sim->sounds.left.at, sizeof sim->sounds.left.at);
}

void ow_sound(ow_sim *sim, int32_t id, int32_t who, int32_t volume, const int32_t pos[3])
{
    ow_sim_audio_event ev;
    uint32_t bit = 0u, *begun;
    int32_t at[3];
    if (sim == NULL || id < 0) return;
    sound_fill_in(sim, &who, &pos, at);
    begun = sound_begun(&sim->sounds, id, who, &bit);
    if (begun != NULL) *begun |= bit;
    if (id == 0x88) sim->sounds.lift = 1;
    ev = sound_request(sim, OW_SOUND_BEGINS, id, who, volume, pos);
    sound_ask(sim, &ev);
}

void ow_sound_of_music(ow_sim *sim, int32_t id, int32_t volume)
{
    ow_sound(sim, id, OW_SOUND_NOBODY, OW_SOUND_AS_IT_IS, NULL);
    sim->audio_events[sim->audio_event_count - 1u].music = volume;
}

void ow_sound_along(ow_sim *sim, int32_t id, int32_t who, const int32_t pos[3])
{
    ow_sim_audio_event ev;
    uint32_t bit = 0u;
    const uint32_t *begun;
    int32_t at[3];
    if (sim == NULL) return;
    sound_fill_in(sim, &who, &pos, at);
    ev = sound_request(sim, OW_SOUND_GOES, id, who, OW_SOUND_AS_IT_IS, pos); /* 0x77 fades by this one, begun or not */
    begun = sound_begun(&sim->sounds, id, who, &bit);
    if (begun != NULL && (*begun & bit) != 0u) sound_ask(sim, &ev);
}

void ow_sound_end(ow_sim *sim, int32_t id, int32_t who)
{
    uint32_t bit = 0u, any = 0u, *begun;
    const int32_t *pos = NULL;
    int32_t at[3];
    size_t i;
    if (sim == NULL) return;
    sound_fill_in(sim, &who, &pos, at);
    begun = sound_begun(&sim->sounds, id, who, &bit);
    if (begun == NULL) return;
    if (who == OW_SOUND_NOBODY) {
        for (i = 0u; i < sizeof sim->sounds.begun[id] / sizeof *begun; i++) {
            any |= sim->sounds.begun[id][i];
            sim->sounds.begun[id][i] = 0u;
        }
    } else {
        any = *begun & bit;
        *begun &= ~bit;
    }
    if (any != 0u) {
        const ow_sim_audio_event ev = sound_request(sim, OW_SOUND_ENDS, id, who, OW_SOUND_AS_IT_IS, NULL);
        sound_ask(sim, &ev);
    }
}

int32_t ow_sound_number(ow_sim *sim)
{
    const int32_t number = sim->sounds.next;
    sim->sounds.next = number + 1 < 250 ? number + 1 : 0;
    return number;
}

void ow_sounds_update(ow_sim *sim)
{
    const int32_t wings = sim->player.combat.body.glider_active != 0u;
    if (!wings) ow_sound_end(sim, 0x80, OW_SOUND_NOBODY); /* they hold nothing any more */
    if (wings != sim->sounds.wings)
        ow_sound(sim, wings ? 0x53 : 0x6C, OW_SOUND_NOBODY, OW_SOUND_AS_IT_IS, ow_sound_his_place(sim));
    sim->sounds.wings = wings;
}

void ow_sound_flame(ow_sim *sim, const int32_t pos[3])
{
    ow_sounds *s = &sim->sounds;
    const int32_t away = ow_proj_dist_approx(pos, sim->ear);
    if (s->flame && away > s->flame_away) return;
    s->flame      = 1;
    s->flame_away = away;
    memcpy(s->flame_at, pos, sizeof s->flame_at);
}

/* What there is one of in a frame, in the order in which it is heard. Of the last
 * there are two. */
static const uint8_t SPOTS[OW_SOUND_SPOTS] = {0x9C, 0x56, 0x51, 0x75, 0x55, 0x57, 0x6F, 0x6F};

void ow_sound_near(ow_sim *sim, int32_t id, const int32_t pos[3])
{
    ow_sound_spot *n = sim->sounds.near_by, his = {1, {pos[0], pos[1], pos[2]}};
    size_t i;
    int first = 1;
    for (i = 0u; i < OW_SOUND_SPOTS; i++) {
        const ow_sound_spot was = n[i];
        if (SPOTS[i] != id) continue;
        if (was.there && first && ow_proj_dist_approx(his.at, sim->ear) >= ow_proj_dist_approx(was.at, sim->ear)) continue;
        n[i] = his;
        if (!was.there) return;
        his = was; /* he is the second now, whoever that was before */
        first = 0;
    }
}

/* ---- the level's own ------------------------------------------------------ */

void ow_sounds_reset(ow_sim *sim)
{
    ow_sounds *s = &sim->sounds;
    memset(s, 0, sizeof *s);
    s->wings     = ow_mis_has_wings(&sim->mission); /* 0x48B993 */
    s->level     = sound_level(sim->mission.environment_stem);
    s->far       = -1;
    s->generator = s->level == RAG02;
}

void ow_sound_event(ow_sim *sim, int mode)
{
    ow_sounds *s = &sim->sounds;
    if (mode == 1) s->humming = 1;
    if (mode == 2) ow_sound(sim, 0x92, OW_SOUND_NOBODY, OW_SOUND_AS_IT_IS, NULL);
    if (mode == 5) {
        ow_sound(sim, 0x54, OW_SOUND_NOBODY, OW_SOUND_AS_IT_IS, NULL);
        ow_sound(sim, 0x4E, OW_SOUND_NOBODY, OW_SOUND_AS_IT_IS, NULL);
    }
    if (mode == 6) {
        s->ticks = 0;
        s->calls = 1;
    }
    ow_music_script(sim, mode);
}

void ow_sound_of_structure_ends(ow_sim *sim, int32_t id)
{
    if (id == 0x54) { /* it is no sound that goes on, but a burst that is heard everywhere */
        ow_sound(sim, 0x4F, OW_SOUND_NOBODY, OW_SOUND_AS_IT_IS, NULL);
        ow_sound(sim, 0x4E, OW_SOUND_NOBODY, OW_SOUND_AS_IT_IS, NULL);
    } else {
        ow_sound_end(sim, id, OW_SOUND_NOBODY);
    }
    if (id == 0x8E) sim->sounds.generator = 0;
}

/* It is heard there now, or not at all. */
static void sound_there(ow_sim *sim, int32_t id, int32_t who, int32_t volume, const int32_t *pos)
{
    if (pos != NULL)
        ow_sound(sim, id, who, volume, pos);
    else
        ow_sound_end(sim, id, who);
}

/* The one of those places that is nearest to the ear */
static const int32_t *sound_nearest(const ow_sim *sim, const int32_t (*places)[3], int32_t count)
{
    const int32_t *best = NULL;
    int32_t i;
    for (i = 0; i < count; i++)
        if (best == NULL || ow_proj_dist_approx(places[i], sim->ear) < ow_proj_dist_approx(best, sim->ear)) best = places[i];
    return best;
}

/* The same of the structures that sound like that and stand. When it is the
 * sixth or a later one, nothing is heard (0x4AF8DF). */
static const int32_t *sound_nearest_structure(const ow_sim *sim, int32_t id)
{
    const ow_structures *st = &sim->structures;
    const int32_t *best = NULL;
    int32_t i, n = 0, which = 0;
    for (i = 0; i < st->count; i++) {
        const ow_struct_slot *q = &st->slots[i];
        if (q->sound_id != id || !q->active) continue;
        if (best == NULL || ow_proj_dist_approx(q->heard_at, sim->ear) < ow_proj_dist_approx(best, sim->ear)) {
            best  = q->heard_at;
            which = n;
        }
        n++;
    }
    return which < 5 ? best : NULL;
}

/* The picture that an animation shows which is part of a structure: way leads to
 * it, by the places of the pointers. -1 when the structure is not whole any more. */
static int sound_picture(const ow_sim *sim, const ow_struct_slot *q, const uint8_t *way)
{
    const ow_dpc_scene *dpc = &sim->dpc;
    uint32_t at = q->node_off;
    if (dpc->raw_data == NULL || (size_t)at + 0x24u > dpc->raw_size || dpc->raw_data[at + 7u] != 0u) return -1;
    for (; *way != 0u; way++) {
        const uint8_t *p = dpc->raw_data + at + *way;
        const uint32_t to = (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
        if (!ow_dpc_walk_ptr(dpc, to, 0x24u, &at)) return -1;
    }
    return dpc->raw_data[at + 0xCu];
}

static void sound_of_structures(ow_sim *sim)
{
    static const uint8_t SAW[] = {0x10, 0x1C, 0}, PRESS[] = {0x10, 0x18, 0x18, 0x14, 0x08, 0x18, 0}, MACHINE[] = {0x10, 0x20, 0};
    static const int32_t DISHES[2][3] = {{-7132, 22291, 22732}, {-7170, 17858, 22600}}; /* 0x52BD74 */
    ow_sounds *s = &sim->sounds;
    ow_structures *st = &sim->structures;
    int32_t i, who = -1, shows;
    for (i = 0; i < st->count; i++) {
        const ow_struct_slot *const q = &st->slots[i];
        if (q->sound_id < 0) continue;
        if (++who >= OW_SOUND_EMITTERS) return;
        switch (q->sound_id) {
        case 0x83:
            shows = sound_picture(sim, q, SAW);
            if (shows == 1 || shows == 0x31 || shows == 0x61) {
                ow_sound_end(sim, 0x83, i);
                ow_sound(sim, 0x83, i, OW_SOUND_AS_IT_IS, q->heard_at);
            } else {
                ow_sound_along(sim, 0x83, i, q->heard_at);
            }
            break;
        case 0x84:
            if (sound_picture(sim, q, PRESS) != 5) {
                ow_sound_along(sim, 0x85, who, q->heard_at);
            } else if (s->sounded[who]) { /* every other frame */
                s->sounded[who] = 0u;
            } else {
                s->sounded[who] = 1u;
                ow_sound_end(sim, 0x85, who);
                ow_sound(sim, 0x85, who, OW_SOUND_AS_IT_IS, q->heard_at);
            }
            break;
        case 0x85:
            if (!q->active) break;
            ow_sound_near(sim, 0x56, q->heard_at);
            shows = sound_picture(sim, q, MACHINE);
            if (shows == 1 && s->machine == 0 && !s->sounded[4]) {
                s->sounded[4] = 1u;
                ow_sound(sim, 0x85, who, OW_SOUND_AS_IT_IS, q->heard_at);
            } else if (shows == 2 && s->sounded[4]) {
                s->sounded[4] = 0u;
            } else {
                ow_sound_along(sim, 0x85, who, q->heard_at);
            }
            s->machine = shows;
            break;
        case 0x91:
            if (!q->active) break;
            ow_sound(sim, 0x91, 0, OW_SOUND_AS_IT_IS, DISHES[0]);
            ow_sound(sim, 0x91, 1, OW_SOUND_AS_IT_IS, DISHES[1]);
            break;
        case 0x8E:
            if (q->active) ow_sound(sim, 0x8E, who, OW_SOUND_AS_IT_IS, q->heard_at);
            break;
        case 0x90:
            if (q->active && !s->generator) ow_sound(sim, 0x90, who, OW_SOUND_AS_IT_IS, q->heard_at);
            break;
        case 0x8B: /* only the nearest, but the music counts them */
            sim->music.machines += q->active != 0;
            break;
        default: /* 0x98: only the nearest */
            break;
        }
    }
}

/* What only one level has */
static void sound_of_level(ow_sim *sim)
{
    static const int32_t PYLON[3] = {-21177, -28369, -48387}, HUM[3] = {-14721, 15939, -8336}, CALL[3] = {-324, 26472, 5572};
    static const int32_t GENERATOR[3] = {2321, 46460, 39572}, DEEP[3] = {0, 7868, -37191};
    static const int32_t FALLS[2][3] = {{2611, 29522, 400}, {-387, 54900, 9468}}; /* 0x52BD98 */
    static const int32_t FAR[8][3] = { /* 0x52BC60 */
        {0, 0, 66944},        {-16384, -16384, 55808}, {-16384, 16384, 81664}, {16384, 8192, 84608},
        {8192, -8192, 46016}, {8192, 16384, 57216},    {-8192, -8192, 50816},  {0, 8192, 46016}
    };
    static const int32_t FIRES[7][3] = { /* 0x52BE28 */
        {15659, 91083, 5152}, {15659, 77877, 5152}, {11859, 79050, 5152}, {7035, 80679, 5152},
        {5202, 78521, 7200},  {12032, 82250, 7200}, {10291, 83934, 8224}
    };
    static const int32_t PIPES[9][3] = { /* 0x52BDBC */
        {-24800, 51293, 42142}, {-25778, 49117, 42080}, {-27847, 48954, 42118}, {-28056, 53652, 42039}, {-25759, 53526, 42165},
        {-2298, 51421, 36283},  {3899, 50158, 36209},   {5810, 45486, 36279},   {770, 42971, 36383}
    };
    static const int32_t POOLS[2][6][3] = { /* 0x52BD08, 0x52BCC0 */
        {{-18135, 96078, -66447}, {-16434, 99378, -66447}, {-12002, 98838, -66447}, {-10762, 95568, -66447},
         {-14000, 97000, -66447}, {-527, 135871, -79712}},
        {{-6054, 9341, -16755}, {-5881, 5667, -16682}, {-5884, 4709, -16455}, {-5610, -346, -15652}, {-4920, 6960, -11596},
         {-7572, 4148, -11772}}
    };
    static const int32_t HUMS[3][3] = {{137, -130, 19334}, {-20032, -23, 174}, {56, -83, 3334}}; /* 0x52BD50 */
    ow_sounds *s = &sim->sounds;
    const int32_t *const he = ow_sound_his_place(sim);
    const int under = sim->player.combat.body.in_water != 0u;
    int32_t shaft[4][3] = {{-14524, -5766, -17342}, {725, -13872, -17342}, {14864, 886, -17342}, {3825, 13115, -17342}}, i;

    switch (s->level) {
    case ANUB01: case ANUB02:
        sound_there(sim, 0x8B, 1, OW_SOUND_AS_IT_IS, sound_nearest_structure(sim, 0x8B));
        break;
    case DEAD03:
        sound_there(sim, 0x98, 2, OW_SOUND_AS_IT_IS, sound_nearest_structure(sim, 0x98));
        if (!s->comets) break;
        if (s->far < 1) {
            s->far = (int32_t)(ow_sim_next_rand(sim) & 7u) + 1;
            ow_sound(sim, 0x9A, OW_SOUND_NOBODY, OW_SOUND_AS_IT_IS, FAR[ow_sim_next_rand(sim) % 8u]);
        } else {
            s->far--;
        }
        break;
    case OASIS01: case OASIS1M:
        ow_sound(sim, 0x87, 0, under ? 33 : 99, sound_nearest(sim, FALLS, 2));
        break;
    case OASIS04: case OASIS06: case OASIS07: case DEAD02: case DEAD2M:
        if (s->lift_was && !s->lift) { /* it stops */
            ow_sound(sim, 0x89, OW_SOUND_NOBODY, OW_SOUND_AS_IT_IS, NULL);
            ow_sound_end(sim, 0x88, OW_SOUND_NOBODY);
        }
        s->lift_was = s->lift;
        s->lift     = 0;
        break;
    case MIK01:
        ow_sound(sim, 0x59, 0x25, OW_SOUND_AS_IT_IS, sound_nearest(sim, FIRES, 7));
        break;
    case RAG02: /* but not at the far end, down there */
        sound_there(sim, 0x8E, 3, OW_SOUND_AS_IT_IS, s->generator ? sound_nearest(sim, PIPES, 9) : NULL);
        if (s->generator && (he[0] > -24000 || he[2] > 0x9150))
            ow_sound(sim, 0x8F, 2, OW_SOUND_AS_IT_IS, GENERATOR);
        else
            ow_sound_end(sim, 0x8F, OW_SOUND_NOBODY);
        break;
    case DEAD04: /* in the walls of the shaft, as high as he is, but not below */
        for (i = 0; i < 4 && sim->ear[2] > shaft[i][2]; i++) shaft[i][2] = sim->ear[2];
        ow_sound(sim, 0x98, 1, OW_SOUND_AS_IT_IS, PYLON);
        ow_sound(sim, 0x95, 1, OW_SOUND_AS_IT_IS, sound_nearest(sim, (const int32_t (*)[3])shaft, 4));
        break;
    case JUG01:
        if (s->humming) ow_sound(sim, 0x9F, 1, OW_SOUND_AS_IT_IS, HUM);
        break;
    default:
        break;
    }

    sound_there(sim, 0x9C, 1, OW_SOUND_AS_IT_IS, s->near_by[0].there ? s->near_by[0].at : NULL);

    if (s->calls) {
        if (s->called < 12 && s->ticks > 400) {
            ow_sound(sim, 0x82, 1, OW_SOUND_AS_IT_IS, sim->ear);
            s->ticks = 0;
            s->called++;
        } else {
            ow_sound_along(sim, 0x82, 1, sim->ear);
        }
        ow_sound(sim, 0x8A, 2, OW_SOUND_AS_IT_IS, CALL);
    }

    if (s->level == RAG04 || s->level == RAG06) ow_sound(sim, 0x81, 1, OW_SOUND_AS_IT_IS, HUMS[0]);
    if (s->level == DEAD01 || s->level == DEAD1M) ow_sound(sim, 0x81, 1, OW_SOUND_AS_IT_IS, HUMS[1]);
    if (s->level == RAG4M) ow_sound(sim, 0x81, 1, OW_SOUND_AS_IT_IS, HUMS[2]);

    if (s->level == DEAD02) ow_sound(sim, 0x77, 2, OW_SOUND_AS_IT_IS, under ? sim->ear : DEEP);
    if (s->level == ANUB04 || s->level == ANUB05) {
        if (under)
            ow_sound(sim, 0x77, 4, OW_SOUND_AS_IT_IS, sim->ear);
        else
            ow_sound(sim, 0x77, 4, 60, sound_nearest(sim, POOLS[s->level == ANUB05], 6));
    }
}

void ow_sounds_frame(ow_sim *sim)
{
    ow_sounds *s = &sim->sounds;
    size_t i;
    memcpy(sim->ear, sim->camera.pos, sizeof sim->ear);
    if (s->flame)
        ow_sound(sim, 0x38, 1, OW_SOUND_AS_IT_IS, s->flame_at);
    else
        ow_sound_end(sim, 0x38, OW_SOUND_NOBODY);
    s->flame = 0;
    sound_of_structures(sim);
    sound_of_level(sim);
    for (i = 1u; i < OW_SOUND_SPOTS; i++)
        sound_there(sim, SPOTS[i], i != OW_SOUND_SPOTS - 2u, OW_SOUND_AS_IT_IS, s->near_by[i].there ? s->near_by[i].at : NULL);
    memset(s->near_by, 0, sizeof s->near_by);
    ow_music_frame(sim);
    s->ticks += sim->clock.dt_ticks;
}

/* ---- voices --------------------------------------------------------------- */

static void sound_voice(ow_sim *sim, ow_sound_op op, int32_t number)
{
    ow_sim_audio_event ev;
    memset(&ev, 0, sizeof ev);
    ow_ai_noises(sim);
    ev.op      = op;
    ev.voice   = 1u;
    ev.sfx_id  = number;
    ev.who     = OW_SOUND_NOBODY;
    ev.vol_pct = OW_SOUND_AS_IT_IS;
    sound_ask(sim, &ev);
}

void ow_sound_voice(ow_sim *sim, int32_t number)
{
    if (sim != NULL) sound_voice(sim, OW_SOUND_BEGINS, number < 0 ? 0 : number);
}

void ow_sound_hush(ow_sim *sim)
{
    if (sim != NULL) sound_voice(sim, OW_SOUND_ENDS, -1);
}

int ow_voice_file(int32_t number, int she, char file[OW_VOICE_FILE])
{
    static const char *const his[45] = { /* 0x529B68 */
        "judd/judmik", "judd/judo3", "judd/judo4", "judd/judo6", "judd/juda2", "judd/juda3", "judd/juda4",
        "judd/judr1", "judd/judr6", "judd/judd1", "judd/judd2", "judd/judd4a", "judd/judd4b", "judd/judma1",
        "judd/judma2", "judd/judma3", "judd/hooah", "judd/judres1", "judd/judres2", "judd/judres3", "judd/judres4",
        "judd/judms1", "judd/judms2", "judd/judms3", "judd/judmf1", "judd/judmf2", "judd/judmf3", "judd/juddie2",
        "judd/juddie1", "judd/juddie3", "judd/juddie4", "judd/judidle1", "judd/judidle2", "judd/judidle3",
        "judd/judidle4", "taunts/juddt1", "taunts/juddt2", "taunts/juddt5", "taunts/juddt6", "taunts/juddt12",
        "taunts/juddt22", "taunts/juddt41", "judd/judbc1", "judd/judbc2", "judd/judbc3"
    };
    static const char *const hers[45] = { /* 0x529AB4 */
        "jet/jetmik", "jet/jeto3", "jet/jeto4", "jet/jeto6", "jet/jeta2", "jet/jeta3", "jet/jeta4", "jet/jetr1",
        "jet/jetr6", "jet/jetd1", "jet/jetd2", "jet/jetd4", "jet/jetbc2", "jet/jetma1", "jet/jetma2", "jet/jetma3",
        "jet/jetma4", "jet/jetres1", "jet/jetres2", "jet/jetres3", "jet/jetres4", "jet/jets1", "jet/jets2",
        "jet/jets3", "jet/jetmf1", "jet/jetmf2", "jet/jetmf3", "jet/jetdie1", "jet/jetdie2", "jet/jetdie3",
        "jet/jetdie4", "jet/jetidle1", "jet/jetidle2", "jet/jetidle3", "jet/jetidle4", "taunts/jett1",
        "taunts/jett2", "taunts/jett5", "taunts/jett6", "taunts/jett12", "taunts/jett22", "taunts/jett41",
        "jet/jetbc1", "jet/jetbc2", "jet/jetbc3"
    };
    static const char *const others[81] = { /* 0x529C1C, from 50 on */
        "teammate/sarge", "cmders/h_mik1", "cmders/h_mik2", "teammate/sargdead", "teammate/prowler1",
        "teammate/prowler2", "teammate/prowler3", "teammate/prowler4", "teammate/prowler5", "cmders/h_mik3",
        "cmders/w_j1a", "cmders/w_j1b", "cmders/w_j1c", "cmders/w_j1d", "cmders/h_o1a", "cmders/h_o1b",
        "cmders/h_o1c", "cmders/h_o1d", "cmders/h_o1e", "cmders/h_o2a", "cmders/h_o2b", "cmders/h_o2c",
        "cmders/h_o3a", "cmders/h_o3b", "cmders/h_o4a", "cmders/h_o4b", "cmders/h_o4c", "cmders/h_o5a",
        "cmders/h_o6a", "cmders/h_o6b", "cmders/h_o6c", "cmders/h_o7a", "cmders/h_o7b", "cmders/h_a1a",
        "cmders/h_a1b", "cmders/h_a2a", "cmders/h_a2b", "teammate/science1", "teammate/science2", "cmders/h_a3a",
        "cmders/h_a3b", "cmders/h_a4a", "cmders/h_a5a", "cmders/h_a5b", "cmders/w_r1a", "cmders/w_r1b",
        "cmders/w_r2a", "cmders/w_r4a", "cmders/w_r4b", "cmders/w_r5a", "cmders/w_r5b", "cmders/w_r5c",
        "cmders/w_r6a", "cmders/w_r6b", "cmders/w_r6c", "cmders/w_j2a", "cmders/w_j2b", "cmders/w_j2c",
        "cmders/w_j2a", "cmders/w_j3a", "cmders/w_j3b", "cmders/w_j3c", "cmders/w_j3d", "cmders/w_d1a",
        "cmders/w_d1b", "cmders/w_d1c", "cmders/w_d2a", "cmders/w_d2b", "cmders/w_d3a", "cmders/w_d3b",
        "cmders/w_d4a", "cmders/w_d4b", "cmders/w_d4c", "cmders/r_1", "cmders/r_2", "cmders/b_1", "cmders/b_3a",
        "cmders/b_3b", "teammate/ramirez1", "teammate/ramirez2", "cmders/h_mik3"
    };
    static const char *const announcer[OW_NET_LINES] = { /* 0x520D44 to 0x522500 */
        "gameover", "timeexpi", "scorelim", "solesurv", "freefor", "rulesimp", "assassin", "seekdest", "smear",
        "teamwar", "capture", "captflag", "combatbb", "shootbal", "letsgo", "pickitup", "bluelead", "redlead",
        "../judd/judbc1", "../jet/jetma2", "targterm", "youarecy", "newcybor", "regenera", "blutaken", "redtaken",
        "bluretur", "redretur", "bluereco", "redrecov", "bluecapt", "redcapt", "blueteam", "redteam", "youwon",
        "congrats", "youwin", "youlose"
    };
    const char *name = NULL;
    file[0] = '\0';
    if (number >= OW_NETWORK_LINES && number < OW_NETWORK_LINES + OW_NET_LINES) {
        name = announcer[number - OW_NETWORK_LINES];
        if (name[0] == '.') snprintf(file, OW_VOICE_FILE, "voices/%s.wav", name + 3);
        else snprintf(file, OW_VOICE_FILE, "voices/network/%s.wav", name);
        return 1;
    }
    if (number >= OW_TAUNT_LINES && number < OW_TAUNT_LINES + 200) {
        snprintf(file, OW_VOICE_FILE, "voices/taunts/%s%d.wav", number - OW_TAUNT_LINES >= 100 ? "jett" : "juddt",
                 (int)((number - OW_TAUNT_LINES) % 100));
        return 1;
    }
    if (number >= OW_MARINE_LINES) {
        int32_t strings[3];
        (void)ow_marine_line_show(number, file, strings);
        return file[0] != '\0';
    }
    if (number >= 0 && number < 45) name = she ? hers[number] : his[number];
    if (number >= 50 && number < 50 + 81) name = others[number - 50];
    if (name != NULL) snprintf(file, OW_VOICE_FILE, "voices/%s.wav", name);
    return name != NULL;
}

/* ---- the game's own sounds ------------------------------------------------- */

const ow_sound_info *ow_sound_look_up(int32_t id, int32_t *bank, int32_t *index)
{
#define N(most, fades) {most, fades, 159}
    static const ow_sound_info sounds[0xA4] = { /* 0x52BE80 */
        N(2, 75), N(3, 75), N(1, 40), N(1, 40), N(1, 75), N(1, 75), N(1, 50), N(1, 50), /* 0x00 */
        N(2, 75), N(2, 75), N(2, 75), N(2, 75), N(3, 100), N(3, 100), N(2, 100), N(2, 75), /* 0x08 */
        N(2, 75), N(2, 75), N(2, 50), N(2, 50), N(2, 100), N(2, 100), N(2, 75), N(2, 75), /* 0x10 */
        N(3, 50), N(3, 50), N(3, 50), {3, 100, 31}, N(2, 75), N(2, 75), N(1, 120), N(1, 120), /* 0x18 */
        N(3, 200), N(3, 35), N(7, 200), N(3, 100), N(3, 100), N(2, 100), N(6, 100), N(5, 50), /* 0x20 */
        N(5, 100), N(3, 70), N(4, 100), N(3, 100), {4, 110, 367}, N(4, 150), N(1, 100), N(1, 100), /* 0x28 */
        N(1, 100), N(1, 100), N(1, 100), N(1, 100), N(5, 75), N(7, 100), N(5, 75), N(5, 100), /* 0x30 */
        N(1, 100), N(5, 100), N(5, 75), N(2, 50), N(2, 150), N(2, 50), N(1, 100), N(5, 75), /* 0x38 */
        N(1, 150), N(9, 90), N(1, 150), N(7, 40), N(1, 50), {3, 30, 607}, N(1, 150), N(1, 50), /* 0x40 */
        {2, 50, 367}, N(1, 100), N(1, 50), N(1, 50), N(5, 50), N(3, 50), {5, 40, 367}, N(5, 30), /* 0x48 */
        N(1, 100), N(1, 130), N(8, 50), N(1, 100), {2, 50, -1}, N(1, 80), N(1, 150), N(1, 50), /* 0x50 */
        N(1, 50), N(4, 135), N(1, 50), N(2, 75), N(2, 50), N(2, 50), N(1, 100), N(5, 100), /* 0x58 */
        N(1, 100), N(1, 30), N(3, 75), N(1, 100), N(1, 100), N(1, 100), N(1, 50), N(5, 50), /* 0x60 */
        N(5, 100), {2, 50, -1}, N(5, 85), N(2, 65), N(2, 100), N(2, 50), N(2, 50), N(2, 90), /* 0x68 */
        N(1, 50), N(2, 50), N(2, 50), N(2, 50), N(3, 75), N(2, 50), N(3, 200), N(1, 50), /* 0x70 */
        N(1, 50), N(1, 50), N(1, 50), N(2, 50), N(1, 50), N(9, 50), N(5, 50), N(1, 50), /* 0x78 */
        N(1, 100), N(1, 100), {1, 50, 367}, N(8, 40), {8, 45, 31}, {8, 45, 31}, N(1, 100), {1, 150, 367}, /* 0x80 */
        N(1, 50), N(2, 50), {1, 75, 367}, {1, 50, 31}, {1, 100, -1}, {1, 50, -1}, {2, 350, 367}, {1, 170, 607}, /* 0x88 */
        {1, 150, 607}, {2, 300, 367}, {1, 100, -1}, {1, 25, 2047}, {1, 25, 2047}, N(1, 175), {1, 25, 2047}, {1, 25, 2047}, /* 0x90 */
        N(1, 150), N(1, 50), {6, 100, 2047}, {1, 50, 607}, {1, 50, 607}, {8, 40, 607}, {1, 50, -1}, {1, 50, -1}, /* 0x98 */
        {1, 25, 2047}, {1, 25, 2047}, {1, 25, 2047}, {1, 25, 2047} /* 0xA0 */
    };
#undef N
    /* the first of each bank: 0 is gry/oc.gry, the others belong to a level */
    static const uint8_t first[][2] = {{0x00, 0},  {0x83, 4},  {0x87, 7},  {0x88, 9},  {0x8B, 11}, {0x8D, 15},
                                       {0x8E, 16}, {0x91, 20}, {0x93, 24}, {0x9F, 25}, {0xA0, 28}};
    size_t i = sizeof first / sizeof first[0] - 1u;
    if (id < 0 || id >= (int32_t)(sizeof sounds / sizeof sounds[0])) return NULL;
    while (id < first[i][0]) i--;
    *bank  = first[i][1];
    *index = id - first[i][0];
    return &sounds[id];
}

const char *ow_sound_bank(const char *level)
{
    switch (levels[sound_level(level)].bank) {
    case 4: return "gry/o2.gry";
    case 7: return "gry/o5.gry";
    case 9: return "gry/o7.gry";
    case 11: return "gry/a2.gry";
    case 15: return "gry/r1.gry";
    case 16: return "gry/r2.gry";
    case 20: return "gry/r6.gry";
    case 24: return "gry/d4.gry";
    case 25: return "gry/j1.gry";
    case 28: return "gry/q.gry";
    default: return NULL;
    }
}

/* ---- as text -------------------------------------------------------------- */

size_t ow_sound_text(const ow_sim *sim, int picture, char *out, size_t cap)
{
    const uint32_t updated = sim->sounds.updated < sim->audio_event_count ? sim->sounds.updated : sim->audio_event_count;
    const uint32_t end = picture ? sim->audio_event_count : updated;
    size_t n = 0u;
    uint32_t i;
    if (cap > 0u) out[0] = '\0';
    for (i = picture ? updated : 0u; i < end; i++) {
        const ow_sim_audio_event *ev = &sim->audio_events[i];
        const char *const next = n > 0u ? ";" : "";
        int more;
        if (ev->voice != 0u) {
            char file[OW_VOICE_FILE];
            const int says = ow_voice_file(ev->sfx_id, sim->player.combat.gender != 0, file);
            /* without voices/ and .wav */
            more = snprintf(out + n, cap - n, "%s\"%.*s\"", next, says ? (int)strlen(file) - 11 : 0, says ? file + 7 : "");
        } else {
            char who[16] = "", loud[16] = "", at[48] = "";
            if (ev->who != OW_SOUND_NOBODY) snprintf(who, sizeof who, ".%d", (int)ev->who);
            if (ev->vol_pct != OW_SOUND_AS_IT_IS) snprintf(loud, sizeof loud, "*%d", (int)ev->vol_pct);
            if (ev->positional) snprintf(at, sizeof at, "@%d,%d,%d", (int)ev->pos[0], (int)ev->pos[1], (int)ev->pos[2]);
            more = snprintf(out + n, cap - n, "%s%s%x%s%s%s", next,
                            ev->op == OW_SOUND_GOES ? ">" : ev->op == OW_SOUND_ENDS ? "/" : "", (unsigned)ev->sfx_id,
                            who, loud, at);
        }
        if (more < 0 || (size_t)more >= cap - n) return 0u;
        n += (size_t)more;
    }
    return n;
}
