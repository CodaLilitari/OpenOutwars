/* test_music.c - the music of the missions, and what is to be heard all around
 * him (ow_music.c), against outwars.exe
 *
 * tools/emulate_music.py has the program choose the music in made-up frames, for
 * each row of its table, and prints music_golden.h. This makes the same scenes
 * from the same seed and compares the hashes of what each frame does. It needs
 * no files. With OW_MUSIC_ROW=N the records of that row go to stdout, as the
 * tool's --row prints them.
 *
 * Whole missions of the original are in test_recordings.c. */
#include "standalone/ow_music.h"
#include "standalone/ow_sim.h"
#include "standalone/ow_sounds.h"
#include "../phase3/ow_test.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "music_golden.h"

enum { ROWS = 28, MENUS = 26, NETWORK = 27, SEED = 0x2468ACE1 };

/* ---- the scenes ----------------------------------------------------------- */

static uint32_t g_scenes;

static int32_t pick(int32_t n)
{
    g_scenes = g_scenes * 0x41C64E6Du + 0x3039u;
    return (int32_t)((g_scenes >> 16) & 0x7FFFu) % n;
}

static int32_t span(int32_t n) { return pick(2 * n + 1) - n; }

typedef struct scene {
    int     missions, number, crowd, slow;
    int     wings, sting, generator, under;
    int     stays;  /* as it is now and then, for so long that a piece can begin */
    int     left;   /* and still for so many frames */
    int     edge;   /* how far it is along the edges, or -1 */
    int32_t place[3], ear[3];
    /* of a frame */
    int32_t step, ticks, enemies[4], sorts[3], machines, health, script, wish;
} scene;

static const int CROWDS[6] = {0, 1, 2, 3, 5, 9};

/* The disc is made up: how long its tracks are, in frames, 75 a second */
static int32_t track_length(int32_t track) { return (140 + track * 37 % 80) * 75 + track; }

static void goes_elsewhere(scene *s)
{
    static const int32_t WIDE[5] = {-30000, -24000, -10000, 0, 12000};
    static const int32_t HIGH[12] = {-53000, -47000, -43500, -42200, -20500, -19500, -18500, -10000, 0, 0x8C00, 0x8F00, 0x9200};
    static const int32_t EARS[5][3] = {
        {0x1CE6, 0x47BB, 0x32FB}, {0, 0x9A00, 0x2000}, {0, 0xE000, 0x3400}, {0, 0xBC00, 0x3000}, {0, 0x9470, 0x2A80}};
    const int32_t *ear;
    int k;
    s->place[0] = WIDE[pick(5)];
    s->place[0] += span(900);
    s->place[1] = span(30000);
    s->place[2] = HIGH[pick(12)];
    s->place[2] += span(900);
    ear = EARS[pick(5)];
    for (k = 0; k < 3; k++) s->ear[k] = ear[k] + span(4000);
}

/* The last scene of a row goes along the edges of the places that matter to some of them, a second at a time. */
static void on_the_edge(scene *s)
{
    static const int32_t HIGH[8] = {-52000, -43000, -42000, -20000, -19000, -18000, 0x8CA0, 0x9150};
    static const int32_t EDGES[4] = {0x9470, 0x9F2E, 0xDEA8, 0xE740}, HEIGHTS[7] = {0x2A7F, 0x2A80, 0x2A81, 0x4127, 0x4128, 0x4129, 0x2000};
    const int n = s->edge++, m = n - n / 4;
    s->step     = 1000007;
    s->ticks    = 60;
    s->place[0] = n / 24 % 3 - 24001;
    s->place[2] = HIGH[n % 24 / 3] + n % 3 - 1;
    s->ear[0]   = n % 4 == 3 ? 0x1CE6 + (n / 4 % 2 ? 5300 : 4200) + n / 8 % 3 - 1 : 0;
    s->ear[1]   = n % 4 == 3 ? 0x47BB : EDGES[m % 12 / 3] + m % 3 - 1;
    s->ear[2]   = n % 4 == 3 ? 0x32FB : HEIGHTS[m / 12 % 7];
    s->under    = n >= 112;
}

static void begins(scene *s, int row, int number)
{
    memset(s, 0, sizeof *s);
    s->edge     = number == SCENES - 1 ? 0 : -1;
    s->stays    = number % 2 == 1;
    s->missions = row != NETWORK;
    s->number   = s->missions ? row : pick(40);
    s->crowd    = CROWDS[pick(6)];
    s->slow     = pick(7);
    goes_elsewhere(s);
}

static void goes_on(scene *s)
{
    static const int32_t STEPS[7][2] = {{40007, 2}, {20007, 1}, {80007, 5}, {400007, 24}, {1000007, 60}, {3000007, 180}, {1680007, 100}};
    static const int32_t LONG[5] = {15, 35, 35, 65, 130};
    static const int32_t HEALTH[12] = {100, 100, 80, 76, 75, 66, 65, 46, 45, 40, 10, 0};
    const int32_t *step;
    int k;
    if (s->left > 0) {
        s->left--;
        s->script = 0;
        return;
    }
    if (s->stays && pick(10) == 0) s->left = LONG[pick(5)];
    step     = STEPS[pick(4) ? s->slow : pick(7)];
    s->step  = step[0];
    s->ticks = step[1];
    if (pick(12) == 0) s->crowd = CROWDS[pick(6)];
    for (k = 0; k < 4; k++) s->enemies[k] = pick(3) ? pick(s->crowd + 1) : 0;
    for (k = 0; k < 3; k++) s->sorts[k] = pick(s->stays ? 40 : 9) == 0;
    s->machines   = pick(4);
    s->wings     ^= pick(12) == 0;
    s->generator ^= pick(20) == 0;
    s->under     ^= pick(15) == 0;
    s->sting     |= pick(60) == 0;
    if (pick(20) == 0) {
        goes_elsewhere(s);
    } else {
        for (k = 0; k < 3; k++) s->place[k] += span(120);
        for (k = 0; k < 3; k++) s->ear[k] += span(120);
    }
    s->health = HEALTH[pick(12)];
    if (s->left > 0) { /* with many of them, or with nobody */
        s->enemies[0] = s->enemies[1] = s->enemies[2] = s->enemies[3] = 9 * pick(2);
        s->health = 100;
    }
    s->script = pick(30) == 0 ? 1 + pick(7) : 0;
    if (s->number == MENUS && s->missions && pick(4) == 0) s->wish = pick(7);
    if (s->edge >= 0) on_the_edge(s);
}

/* ---- the port ------------------------------------------------------------- */

static uint32_t fnv(uint32_t h, const char *text)
{
    for (; *text != '\0'; text++) h = (h ^ (uint8_t)*text) * 0x01000193u;
    return h;
}

static void test_every_row(void)
{
    const char *only = getenv("OW_MUSIC_ROW");
    static char text[1024];
    char record[1100];
    ow_sim *sim = (ow_sim *)calloc(1u, sizeof *sim);
    int row, i, k, frame;
    OW_ASSERT(sim != NULL);
    OW_ASSERT_EQ_INT((int)(sizeof music_golden / sizeof music_golden[0]), ROWS);
    ow_sim_init(sim);
    for (row = 0; row < ROWS; row++) {
        uint32_t h = 0x811C9DC5u;
        if (only != NULL && atoi(only) != row) continue;
        g_scenes = (uint32_t)SEED + (uint32_t)row;
        for (i = 0; i < SCENES; i++) {
            scene s;
            begins(&s, row, i);
            sim->mission.atmo_raw.cd_track             = (int16_t)s.number;
            sim->mission.atmo_raw.sound_use_special_id = (int16_t)s.missions;
            memset(sim->music.lengths, 0, sizeof sim->music.lengths);
            for (k = 2; k < OW_MUSIC_TRACKS; k++) ow_music_track(sim, k, track_length(k));
            ow_music_begin(sim);
            ow_sounds_reset(sim);
            for (frame = 0; frame < FRAMES; frame++) {
                int changes = 0, loud = 0;
                goes_on(&s);
                sim->sim_time_us += (uint64_t)s.step;
                sim->clock.dt_ticks = s.ticks;
                if (s.script) ow_sound_event(sim, s.script);
                memcpy(sim->camera.pos, s.ear, sizeof sim->camera.pos);
                memcpy(sim->player.pos, s.place, sizeof sim->player.pos);
                for (k = 0; k < 4; k++) sim->music.enemies[k] += s.enemies[k];
                sim->music.big       = (uint8_t)s.sorts[0];
                sim->music.assassins = (uint8_t)s.sorts[1];
                sim->music.flyer     = (uint8_t)s.sorts[2];
                sim->music.machines  = s.machines;
                sim->music.health    = s.health;
                sim->music.wish      = s.wish;
                sim->sounds.wings     = s.wings;
                sim->sounds.sting     = s.sting;
                sim->sounds.generator = s.generator;
                sim->player.combat.body.in_water = (uint8_t)s.under;
                sim->audio_event_count = 0u;
                if (row == MENUS && i % 2 == 1)
                    ow_music_menu(sim, s.wish); /* which is only the music's part of the frame */
                else
                    ow_sounds_frame(sim);
                for (k = 0; k < (int)sim->audio_event_count; k++) {
                    changes += sim->audio_events[k].music != 0;
                    if (sim->audio_events[k].music != 0) loud = sim->audio_events[k].music;
                }
                text[0] = '\0';
                (void)ow_music_text(sim, text, sizeof text);
                if (sim->music.wants >= 0)
                    snprintf(record, sizeof record, "%s %d %d %d\n", text, changes, loud, (int)sim->music.wants);
                else
                    snprintf(record, sizeof record, "%s %d %d -\n", text, changes, loud);
                h = fnv(h, record);
                if (only != NULL) printf("%d %d %d %s", row, i, frame, record);
            }
        }
        if (only == NULL) OW_ASSERT_EQ_U32((uint16_t)(h ^ h >> 16), music_golden[row]);
    }
    free(sim);
}

/* ---- what it goes by ------------------------------------------------------ */

/* Who counts for how many, by the class of his squad: within its range, within
 * half of it and within a third (0x4B5FCC, 0x4B6024, 0x4B60A0). One class has
 * half as much again each time. */
static void test_who_counts(void)
{
    static const struct {
        int32_t kind, near_by, nearer, close;
        int     big, assassin, flyer;
    } kinds[] = {
        {1, 1, 1, 1, 0, 0, 0},   {2, 1, 1, 1, 0, 0, 0}, {3, 2, 2, 2, 0, 1, 0},    {4, 3, 3, 3, 1, 0, 0},
        {5, 1, 1, 1, 0, 0, 1},   {7, 2, 2, 1, 0, 1, 0}, {8, 1, 1, 0, 0, 0, 0},    {9, 2, 2, 2, 0, 0, 0},
        {0xB, 1, 1, 1, 0, 1, 0}, {0xC, 3, 3, 3, 1, 0, 0}, {0xD, 3, 3, 3, 1, 0, 0}, {0x1C, 3, 3, 3, 1, 0, 0}
    };
    enum { RANGE = 3000 };
    ow_sim *sim = (ow_sim *)calloc(1u, sizeof *sim);
    ow_music *const m = &sim->music;
    size_t i;
    int k, row;
    OW_ASSERT(sim != NULL);
    for (row = 0; row < ROWS; row++)
        for (i = 0u; i < sizeof kinds / sizeof kinds[0]; i++) {
            const int32_t far = kinds[i].kind == 0xD ? RANGE * 3 / 2 : RANGE;
            const int none    = row == 0x10 && kinds[i].kind == 1; /* rag04's music does not care for the laborers */
            const int32_t edges[4] = {far, kinds[i].kind == 0xD ? RANGE : RANGE / 2, kinds[i].kind == 0xD ? RANGE / 2 : RANGE / 3, 0};
            for (k = 0; k < 7; k++) { /* on each edge, and just inside */
                const int32_t away = edges[(k + 1) / 2] - (k % 2 == 0 && k < 6), want = none ? 0 : 1;
                memset(m, 0, sizeof *m);
                m->id = row;
                ow_music_enemy(sim, kinds[i].kind, away, RANGE, k % 3 == 0);
                OW_ASSERT_EQ_INT(m->enemies[0], away < edges[0] ? want * kinds[i].near_by : 0);
                OW_ASSERT_EQ_INT(m->enemies[1], away < edges[1] ? want * kinds[i].nearer : 0);
                OW_ASSERT_EQ_INT(m->enemies[2], away < edges[2] ? want * kinds[i].close : 0);
                OW_ASSERT_EQ_INT(m->enemies[3], away < edges[0] && k % 3 == 0 ? want : 0);
                OW_ASSERT_EQ_INT(m->big, away < edges[0] && kinds[i].big);
                OW_ASSERT_EQ_INT(m->assassins, away < edges[1] && kinds[i].assassin);
                OW_ASSERT_EQ_INT(m->flyer, away < edges[1] && kinds[i].flyer);
            }
        }
    sim->player.max_hp = 80;
    sim->player.hp     = 41;
    ow_music_update(sim);
    OW_ASSERT_EQ_INT(m->health, 51);
    free(sim);
}

/* How long a track is, from the first and the last page of its file */
static void test_the_length_of_a_track(void)
{
    static uint8_t ogg[600];
    memcpy(ogg, "OggS", 4u);
    memcpy(ogg + 28, "\001vorbis\0\0\0\0\002\x44\xAC\0\0", 16u); /* two channels, 44,100 Hz */
    memcpy(ogg + 300, "OggS\0\4", 6u);
    ogg[300 + 6] = 0x88; /* 5,000,000 samples and a half of 588 */
    ogg[300 + 7] = 0x4D;
    ogg[300 + 8] = 0x4C;
    OW_ASSERT_EQ_INT(ow_music_length(ogg, sizeof ogg), 5000584 / 588);
    OW_ASSERT_EQ_INT(ow_music_length(ogg, 320u), 0); /* its last page is not all there: the one before says nothing */
    ogg[28 + 1] = 'x';
    OW_ASSERT_EQ_INT(ow_music_length(ogg, sizeof ogg), 0);
    OW_ASSERT_EQ_INT(ow_music_length(ogg, 20u), 0);
    OW_ASSERT_EQ_INT(ow_music_length(NULL, 0u), 0);
    OW_ASSERT_EQ_INT(ow_music_disc_frames(0x1D020117u), 62 * 75 + 29);
}

/* Which track has to be known to its end */
static void test_a_whole_track(void)
{
    static const struct { int16_t number, missions, track; } rows[] = {
        {0, 1, 0}, {6, 1, 10}, {0x12, 1, 23}, {0x15, 1, 0}, {17, 0, 17}, {31, 0, 31}, {1, 0, 2}, {32, 0, 2}, {27, 1, 27}, {28, 1, 28}
    };
    ow_sim *sim = (ow_sim *)calloc(1u, sizeof *sim);
    char few[12];
    size_t i;
    OW_ASSERT(sim != NULL);
    for (i = 0u; i < sizeof rows / sizeof rows[0]; i++) {
        sim->mission.atmo_raw.cd_track             = rows[i].number;
        sim->mission.atmo_raw.sound_use_special_id = rows[i].missions;
        ow_music_begin(sim);
        OW_ASSERT_EQ_INT(ow_music_whole_track(sim), rows[i].track);
    }
    ow_music_track(sim, -1, 5); /* there are no such tracks */
    ow_music_track(sim, OW_MUSIC_TRACKS, 5);
    ow_music_track(sim, 2, 777);
    ow_music_begin(sim); /* a length is not forgotten */
    OW_ASSERT_EQ_INT(sim->music.lengths[2], 777);
    OW_ASSERT_EQ_INT((int)ow_music_text(sim, few, sizeof few), 0); /* no room for it */
    free(sim);
}

int main(void)
{
    OW_RUN_TEST(test_every_row);
    OW_RUN_TEST(test_who_counts);
    OW_RUN_TEST(test_the_length_of_a_track);
    OW_RUN_TEST(test_a_whole_track);
    fprintf(getenv("OW_MUSIC_ROW") != NULL ? stderr : stdout, "music: %d checks, %d failed\n", ow_test_checks, ow_test_failures);
    return ow_test_failures != 0;
}
