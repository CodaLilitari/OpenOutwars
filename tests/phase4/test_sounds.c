/* test_sounds.c - what is asked of the sounds, in the text that ow_sound_text
 * makes of it, and what the mixer makes of that. The levels are small ones of
 * our own (small_level.h). In the game's own missions all of it is the same as
 * in the original, request by request (tests/phase4/test_recordings.c). With the
 * game's files (OW_TEST_GAME_DIR) the tables are compared with the program's and
 * the mixer plays its sounds, without a device. */
#include "../phase3/ow_test.h"

#include "stage.h"
#include "standalone/ow_doors.h"
#include "standalone/ow_game.h"
#include "standalone/ow_marine.h"
#include "standalone/ow_proj_core.h"
#include "standalone/ow_render_scene.h"
#include "standalone/ow_script_fx.h"
#include "standalone/ow_sounds.h"
#include "vfs/ow_vfs.h"

#if defined(OW_STANDALONE_HAVE_AUDIO) && OW_STANDALONE_HAVE_AUDIO
#include "audio/ow_audio.h"
#endif

static char g_text[16384];

/* What an update asks for, or the picture after it. The player keeps still. */
static const char *heard(stage *s, uint32_t actions, int picture_too)
{
    ow_sim_input in;
    memset(&in, 0, sizeof in);
    in.actions = actions;
    ow_sim_set_input(s->sim, &in);
    s->sim->audio_event_count = 0u;
    ow_sim_step(s->sim, 33u);
    (void)ow_sound_text(s->sim, picture_too, g_text, sizeof g_text);
    return g_text;
}

/* What has been asked for since the last time */
static const char *asked(ow_sim *sim)
{
    sim->sounds.updated = sim->audio_event_count;
    (void)ow_sound_text(sim, 0, g_text, sizeof g_text);
    sim->audio_event_count = 0u;
    return g_text;
}

/* As if the stage were in that level */
static void in_level(stage *s, const char *level)
{
    snprintf(s->sim->mission.environment_stem, sizeof s->sim->mission.environment_stem, "%s", level);
    ow_sounds_reset(s->sim);
}

/* What a picture asks for when the camera is there, without an update */
static const char *from_there(ow_sim *sim, const int32_t camera[3])
{
    if (camera != NULL) memcpy(sim->camera.pos, camera, sizeof sim->camera.pos);
    sim->audio_event_count = sim->sounds.updated = 0u;
    ow_sounds_frame(sim);
    (void)ow_sound_text(sim, 1, g_text, sizeof g_text);
    return g_text;
}

/* ---- requests ------------------------------------------------------------- */

static void test_a_request(void)
{
    static const int32_t here[3] = {1, -2, 3}, there[3] = {-40, 50, 60};
    stage *s = stage_new();
    ow_sim *sim = s->sim;
    char little[8];
    int i;
    stage_open(s, 0, 0, 100);
    asked(sim);
    ow_sound(sim, 0x41, 7, 67, here);
    ow_sound(sim, 0x54, OW_SOUND_NOBODY, OW_SOUND_AS_IT_IS, NULL);
    ow_sound_along(sim, 0x41, 7, there);
    ow_sound_along(sim, 0x41, 8, there); /* these have not begun */
    ow_sound_along(sim, 0x42, 7, there);
    ow_sound_end(sim, 0x41, 8);
    OW_ASSERT_STREQ(asked(sim), "41.7*67@1,-2,3;54;>41.7@-40,50,60");
    ow_sound_end(sim, 0x41, 7);
    ow_sound_along(sim, 0x41, 7, there); /* and this one is over */
    ow_sound_end(sim, 0x41, 7);
    OW_ASSERT_STREQ(asked(sim), "/41.7");
    ow_sound(sim, 0x41, 1, OW_SOUND_AS_IT_IS, NULL);
    ow_sound(sim, 0x41, 249, 0, NULL);
    ow_sound_end(sim, 0x41, OW_SOUND_NOBODY); /* ends them all */
    ow_sound_along(sim, 0x41, 249, there);
    ow_sound_end(sim, 0x41, OW_SOUND_NOBODY);
    OW_ASSERT_STREQ(asked(sim), "41.1;41.249*0;/41");
    ow_sound(sim, -1, 1, OW_SOUND_AS_IT_IS, NULL);
    ow_sound(sim, 0x41, 3, OW_SOUND_AS_IT_IS, NULL);
    sim->sounds.updated = 0u; /* the picture's */
    OW_ASSERT_EQ_INT((int)ow_sound_text(sim, 0, g_text, sizeof g_text), 0);
    OW_ASSERT_EQ_INT((int)ow_sound_text(sim, 1, g_text, sizeof g_text), 4);
    OW_ASSERT_STREQ(g_text, "41.3");
    OW_ASSERT_EQ_INT((int)ow_sound_text(sim, 1, little, 4u), 0); /* no room for the 0 */
    OW_ASSERT_EQ_INT((int)ow_sound_text(sim, 1, little, 5u), 4);
    sim->audio_event_count = 0u;
    for (i = 0; i < (int)OW_SIM_MAX_AUDIO_EVENTS + 5; i++) ow_sound(sim, i & 0x7F, OW_SOUND_NOBODY, OW_SOUND_AS_IT_IS, NULL);
    OW_ASSERT_EQ_U32(sim->audio_event_count, OW_SIM_MAX_AUDIO_EVENTS); /* nobody has listened: the oldest are gone */
    OW_ASSERT_EQ_INT(sim->audio_events[0].sfx_id, 5);
    OW_ASSERT_EQ_INT(sim->audio_events[OW_SIM_MAX_AUDIO_EVENTS - 1u].sfx_id, 4);
    stage_free(s);
}

/* Whoever fills in his number and his place and then does not ask leaves them to
 * the next one, who gets what he does not fill in himself (0xFA2660, 0xFA2684). */
static void test_what_is_left(void)
{
    static const int32_t his[3] = {7, 8, 9}, there[3] = {1, 2, 3};
    stage *s = stage_new();
    ow_sim *sim = s->sim;
    stage_open(s, 0, 0, 100);
    asked(sim);
    ow_sound_left(sim, 3, his);
    ow_sound(sim, 0x4F, OW_SOUND_NOBODY, OW_SOUND_AS_IT_IS, there);
    ow_sound(sim, 0x4F, OW_SOUND_NOBODY, OW_SOUND_AS_IT_IS, there);
    ow_sound_left(sim, 3, his);
    ow_sound(sim, 0x54, OW_SOUND_NOBODY, OW_SOUND_AS_IT_IS, NULL);
    ow_sound_left(sim, 3, his);
    ow_sound(sim, 0x41, 5, OW_SOUND_AS_IT_IS, there);
    ow_sound(sim, 0x41, 3, OW_SOUND_AS_IT_IS, there);
    ow_sound_left(sim, 3, his);
    ow_sound_end(sim, 0x41, OW_SOUND_NOBODY); /* only his */
    ow_sound_left(sim, 3, his);
    ow_sound_along(sim, 0x42, 5, there); /* it has not begun, and still it was asked for */
    ow_sound(sim, 0x54, OW_SOUND_NOBODY, OW_SOUND_AS_IT_IS, NULL);
    OW_ASSERT_STREQ(asked(sim), "4f.3@1,2,3;4f@1,2,3;54.3@7,8,9;41.5@1,2,3;41.3@1,2,3;/41.3;54");
    ow_sound(sim, 0x43, 3, OW_SOUND_AS_IT_IS, there);
    ow_sound_left(sim, 3, his);
    ow_sound_along(sim, 0x43, OW_SOUND_NOBODY, there);
    ow_sound_left(sim, 3, his);
    ow_sound_end(sim, 0x43, 5); /* and that one is not heard either */
    ow_sound(sim, 0x54, OW_SOUND_NOBODY, OW_SOUND_AS_IT_IS, NULL);
    OW_ASSERT_STREQ(asked(sim), "43.3@1,2,3;>43.3@1,2,3;54");
    stage_free(s);
}

/* What the last request tells the mixer (0x4AE6E4 to 0x4AE91A) */
static void told_to_the_mixer(const ow_sim *sim, int32_t loud, int32_t near_by, int32_t far, int hundredths)
{
    const ow_sim_audio_event *ev = &sim->audio_events[sim->audio_event_count - 1u];
    OW_ASSERT_EQ_INT(ev->loud, loud);
    OW_ASSERT_EQ_INT(ev->near_by, near_by);
    OW_ASSERT_EQ_INT(ev->far, far);
    OW_ASSERT_EQ_INT((int)(ev->fades * 100.0f + 0.5f), hundredths);
    OW_ASSERT_EQ_INT(ev->muffled, 0);
}

static void test_what_the_mixer_is_told(void)
{
    static const struct { int32_t ticks, loud, then; } swells[] = {
        {0, 33, 0},    {10, 40, 10},   {50, 70, 50},   {89, 98, 89},   {90, 99, 90},   {91, 99, 91},   {127, 99, 127},
        {128, 99, 128}, {166, 99, 166}, {167, 98, 167}, {200, 73, 200}, {254, 33, 254}, {255, 33, 0},   {300, 0, 0},
        {500, 99, 0}
    };
    static const int32_t here[3] = {1, 2, 3}, deep[3] = {0, 0, -1300}, not_deep[3] = {0, 0, -1299};
    stage *s = stage_new();
    ow_sim *sim = s->sim;
    int32_t *const his = sim->player.pos;
    size_t i;
    int k;
    stage_open(s, 0, 0, 100);
    asked(sim);
    ow_sound(sim, 0x41, 3, OW_SOUND_AS_IT_IS, here); /* as the table says, */
    told_to_the_mixer(sim, OW_SOUND_AS_IT_IS, 159, -1, 90);
    ow_sound(sim, 0x5B, 3, 40, here); /* and as loud as somebody wants it */
    told_to_the_mixer(sim, 40, 159, -1, 75);
    ow_sound(sim, 0x2C, 3, OW_SOUND_AS_IT_IS, NULL);
    told_to_the_mixer(sim, OW_SOUND_AS_IT_IS, 367, -1, 110);

    /* 0x77 falls silent at a certain distance. How fast it fades until then is
     * left from the one before, even if that one has not begun. */
    ow_sound(sim, 0x77, 3, 60, here);
    told_to_the_mixer(sim, 60, 1, 1100, 110);
    ow_sound_along(sim, 0x5B, 4, here);
    ow_sound(sim, 0x77, 3, 60, here);
    told_to_the_mixer(sim, 60, 1, 1100, 75);
    in_level(s, "anub05");
    ow_sound(sim, 0x5B, 3, OW_SOUND_AS_IT_IS, here);
    ow_sound(sim, 0x77, 3, OW_SOUND_AS_IT_IS, here);
    told_to_the_mixer(sim, OW_SOUND_AS_IT_IS, 1, 600, 75);

    /* his own jets, and somebody else's */
    ow_sound(sim, 0x52, 1, OW_SOUND_AS_IT_IS, here);
    told_to_the_mixer(sim, OW_SOUND_AS_IT_IS, 159, -1, 50);
    ow_sound(sim, 0x41, 3, OW_SOUND_AS_IT_IS, here); /* nothing is left of that one */
    ow_sound(sim, 0x52, 11, OW_SOUND_AS_IT_IS, here);
    told_to_the_mixer(sim, OW_SOUND_AS_IT_IS, 31, -1, 50);

    /* In jug01 three of the shots carry farther once a last fight has been heard. */
    for (k = 0; k < 6; k++) {
        static const uint8_t stings[] = {0x93, 0x94, 0xA0, 0xA1, 0xA2, 0xA3}, shots[] = {0x22, 0x28, 0x2B};
        in_level(s, "jug01");
        ow_sound(sim, 0x28, 3, OW_SOUND_AS_IT_IS, here);
        told_to_the_mixer(sim, OW_SOUND_AS_IT_IS, 159, -1, 100);
        ow_sound_along(sim, stings[k], 3, here); /* that does not count */
        ow_sound(sim, 0x95, 3, OW_SOUND_AS_IT_IS, here);
        ow_sound(sim, 0x92, 3, OW_SOUND_AS_IT_IS, here);
        ow_sound(sim, 0x9F, 3, OW_SOUND_AS_IT_IS, here);
        ow_sound(sim, 0x28, 3, OW_SOUND_AS_IT_IS, here);
        told_to_the_mixer(sim, OW_SOUND_AS_IT_IS, 159, -1, 100);
        ow_sound(sim, stings[k], 3, OW_SOUND_AS_IT_IS, here);
        for (i = 0u; i < sizeof shots; i++) {
            ow_sound(sim, 0x41, 3, OW_SOUND_AS_IT_IS, here);
            ow_sound(sim, shots[i], 3, OW_SOUND_AS_IT_IS, here);
            told_to_the_mixer(sim, OW_SOUND_AS_IT_IS, 607, -1, 25);
        }
        ow_sound(sim, 0x41, 3, OW_SOUND_AS_IT_IS, here);
        told_to_the_mixer(sim, OW_SOUND_AS_IT_IS, 159, -1, 90);
    }
    in_level(s, "jug02");
    ow_sound(sim, 0xA0, 3, OW_SOUND_AS_IT_IS, here);
    ow_sound(sim, 0x28, 3, OW_SOUND_AS_IT_IS, here);
    told_to_the_mixer(sim, OW_SOUND_AS_IT_IS, 159, -1, 100);

    /* The force fields' crackling swells and falls. */
    for (i = 0u; i < sizeof swells / sizeof swells[0]; i++) {
        sim->sounds.ticks = swells[i].ticks;
        ow_sound(sim, 0x99, 1, OW_SOUND_AS_IT_IS, here);
        told_to_the_mixer(sim, swells[i].loud, 159, -1, 50);
        OW_ASSERT_EQ_INT(sim->sounds.ticks, swells[i].then);
    }

    /* Nobody hears him land in the depths of oasis02. */
    in_level(s, "oasis02");
    for (k = 0; k < 3; k++) {
        memcpy(his, k == 1 ? deep : not_deep, sizeof deep);
        if (k == 2) in_level(s, "oasis01");
        if (k == 2) memcpy(his, deep, sizeof deep);
        ow_sound(sim, 0x49, 0, OW_SOUND_AS_IT_IS, his);
        OW_ASSERT_EQ_INT(sim->audio_events[sim->audio_event_count - 1u].muffled, k == 1);
        ow_sound(sim, 0x4A, 0, OW_SOUND_AS_IT_IS, his);
        OW_ASSERT_EQ_INT(sim->audio_events[sim->audio_event_count - 1u].muffled, 0);
    }
    stage_free(s);
}

static void test_numbers(void)
{
    stage *s = stage_new();
    int i;
    stage_open(s, 0, 0, 100);
    for (i = 0; i < 600; i++) OW_ASSERT_EQ_INT(ow_sound_number(s->sim), i % 250);
    stage_free(s);
}

static void test_voices(void)
{
    static const struct { int32_t number; int she; const char *file; } files[] = {
        {0, 0, "voices/judd/judmik.wav"},      {0, 1, "voices/jet/jetmik.wav"},      {16, 0, "voices/judd/hooah.wav"},
        {27, 0, "voices/judd/juddie2.wav"},    {41, 1, "voices/taunts/jett41.wav"},  {44, 0, "voices/judd/judbc3.wav"},
        {44, 1, "voices/jet/jetbc3.wav"},      {45, 0, ""},                          {49, 1, ""},
        {50, 0, "voices/teammate/sarge.wav"},  {64, 1, "voices/cmders/h_o1a.wav"},   {130, 0, "voices/cmders/h_mik3.wav"},
        {131, 0, ""},                          {-1, 0, ""},
        {OW_MARINE_LINES + 3000 + 10 * OW_MARINE_LINE_WARNING + 2, 0, "voices/teammate/bubff3.wav"}
    };
    char file[OW_VOICE_FILE];
    stage *s = stage_new();
    size_t i;
    for (i = 0u; i < sizeof files / sizeof files[0]; i++) {
        OW_ASSERT_EQ_INT(ow_voice_file(files[i].number, files[i].she, file), files[i].file[0] != '\0');
        OW_ASSERT_STREQ(file, files[i].file);
    }
    stage_open(s, 0, 0, 100);
    asked(s->sim);
    ow_sound_voice(s->sim, 64);
    ow_sound_voice(s->sim, 16);
    ow_sound(s->sim, 0x54, OW_SOUND_NOBODY, OW_SOUND_AS_IT_IS, NULL);
    ow_sound_hush(s->sim);
    ow_sound_voice(s->sim, -3); /* 0x487A21: the first */
    ow_sound_voice(s->sim, 47);
    OW_ASSERT_STREQ(asked(s->sim), "\"cmders/h_o1a\";\"judd/hooah\";54;\"\";\"judd/judmik\";\"\"");
    stage_free(s);
}

/* ---- shots ---------------------------------------------------------------- */

/* By weapon: its sound, whether it goes along with the shot, whether it ends as
 * that goes off, and what is heard then (0x4B2878, 0x4A9C7A, 0x4AB374) */
static const struct { int sound, goes, ends, burst[2]; } SHOTS[42] = {
    {0x41, 1, 0, {0}},          {0x35, 1, 0, {0}},          {0x3A, 1, 1, {0x4F}},       {0x3D, 1, 1, {0x4F}},
    {0x39, 1, 0, {0}},          {0x43, 1, 1, {0x4F}},       {0x46, 0, 0, {0x4F}},       {0x40, 0, 0, {0x4F}},
    {0x40, 0, 0, {0x4F}},       {0x42, 0, 0, {0x4F}},       {0x34, 1, 1, {0}},          {0x37, 1, 1, {0x4F}},
    {0x3B, 1, 1, {0x4F}},       {0x44, 1, 0, {0x4F}},       {-1, 0, 0, {0}},            {-1, 0, 0, {0x4F}},
    {0x38, 0, 0, {0}},          {0x3C, 1, 0, {0}},          {0x3F, 1, 1, {0x4F}},       {0x36, 1, 0, {0}},
    {0x24, 1, 0, {0}},          {0x23, 1, 0, {0}},          {0x2D, 1, 1, {0x4D}},       {0x26, 1, 1, {0x4F}},
    {0x22, 1, 1, {0x4C}},       {0x27, 1, 1, {0x4C}},       {0x2A, 1, 1, {0x4F}},       {0x29, 1, 1, {0x4F}},
    {0x2C, 1, 1, {0x4F, 0x4E}}, {0x29, 1, 1, {0x4F}},       {0x2B, 1, 0, {0}},          {0x28, 1, 1, {0x4F}},
    {0x45, 1, 0, {0}},          {0x2C, 1, 1, {0x4F}},       {0x4A, 0, 0, {0x4F}},       {0x97, 1, 1, {0x4C}},
    {0x22, 1, 1, {0x4C}},       {0x22, 1, 1, {0x4C}},       {0x28, 1, 0, {0x4F}},       {0x2B, 1, 0, {0x4F}},
    {0x9D, 1, 0, {0x4F}},       {0x37, 1, 0, {0x4F}}
};

/* Each weapon's shot in the air, far away from everything */
static void test_each_shot(void)
{
    int w;
    for (w = 0; w < 41; w++) {
        const int along = w == 35 ? 0x9B : SHOTS[w].sound; /* 0x4A9DB3 */
        const int look = w == 24 || w == 36 ? 24 : w;      /* 0x4756CD */
        stage *s = stage_new();
        const ow_sim_projectile *pr;
        char want[128];
        int n = 0, i;
        stage_open(s, 0, 0, 100);
        stage_run(s, 20, 0u);
        if (ow_proj_kind_of(w)->form == OW_PROJ_FORM_NONE) {
            stage_free(s);
            continue;
        }
        asked(s->sim);
        s->sim->sounds.next = 5;
        pr = shoot(s, w, 0, -3000, 30000, 0, 0);
        OW_ASSERT_EQ_INT(pr->weapon_id, look);
        want[0] = '\0';
        if (w >= 6 && w <= 9) /* they lie still: nobody has them */
            snprintf(want, sizeof want, "%x@0,-3000,30000", (unsigned)SHOTS[w].sound);
        else if (w == 34) /* a boss's bolt, everywhere */
            snprintf(want, sizeof want, "4a.5");
        else if (w == 35)
            snprintf(want, sizeof want, "97.5@0,-3000,30000;9b.5@0,-3000,30000");
        else if (w != 16 && SHOTS[w].sound >= 0)
            snprintf(want, sizeof want, "%x.5@0,-3000,30000", (unsigned)SHOTS[w].sound);
        OW_ASSERT_STREQ(asked(s->sim), want);
        OW_ASSERT_EQ_INT(s->sim->sounds.next, 6);
        stage_step(s, 0u);
        OW_ASSERT_EQ_INT(pr->active, 1);
        (void)heard(s, 0u, 0);
        snprintf(want, sizeof want, ">%x.5@%d,%d,%d", (unsigned)along, (int)pr->pos[0], (int)pr->pos[1], (int)pr->pos[2]);
        OW_ASSERT_EQ_INT(strstr(g_text, want) != NULL, SHOTS[w].goes);
        OW_ASSERT_EQ_INT(strstr(g_text, ">") != NULL, SHOTS[w].goes);
        s->sim->audio_event_count = 0u;
        ow_combat_detonate(s->sim, (int)(pr - s->sim->projectiles));
        OW_ASSERT_EQ_INT(pr->active, 0);
        want[0] = '\0';
        if (SHOTS[w].ends && w != 22 && w != 10) n = snprintf(want, sizeof want, "/%x.5", (unsigned)along);
        for (i = 0; i < 2 && SHOTS[w].burst[i] != 0; i++)
            n += snprintf(want + n, sizeof want - (size_t)n, "%s%x@%d,%d,%d", n > 0 ? ";" : "", (unsigned)SHOTS[w].burst[i],
                          (int)pr->pos[0], (int)pr->pos[1], (int)pr->pos[2]);
        if (w == 22 || w == 10) snprintf(want + n, sizeof want - (size_t)n, "%s/%x.5", n > 0 ? ";" : "", (unsigned)along);
        OW_ASSERT_STREQ(asked(s->sim), want);
        stage_free(s);
    }
}

/* Of several flames the nearest is heard, in the picture. */
static void test_flames(void)
{
    stage *s = stage_new();
    const ow_sim_projectile *near_by;
    char want[64];
    stage_open(s, 0, 0, 100);
    stage_run(s, 20, 0u);
    (void)shoot(s, 16, 3000, 3000, 3000, 0, 0);
    near_by = shoot(s, 16, 0, 200, 600, 0, 0);
    (void)shoot(s, 16, -3000, 3000, 3000, 0, 0);
    stage_step(s, 0u);
    (void)heard(s, 0u, 1);
    snprintf(want, sizeof want, "38.1@%d,%d,%d", (int)near_by->pos[0], (int)near_by->pos[1], (int)near_by->pos[2]);
    OW_ASSERT_STREQ(g_text, want);
    while (near_by->active) (void)heard(s, 0u, 1);
    while (strstr(g_text, "38.1@") != NULL) (void)heard(s, 0u, 1);
    OW_ASSERT_STREQ(g_text, "/38");
    OW_ASSERT_STREQ(heard(s, 0u, 1), "");
    stage_free(s);
}

/* What lies down, and what bounces */
static void test_on_the_ground(void)
{
    static const int bounce[] = {2, 10, 11, OW_WEAP_OUTBALL, 31}, falls[] = {400, 900, 1100, 1450, 1580, 3000};
    int nearly = 0;
    const small_box deep = {-4000, 4000, -4000, 8000, -4000, 0};
    size_t i;
    stage *s = stage_bare();
    small_hang(&s->level, SMALL_THINGS, small_solid(&s->level, 0u, deep));
    stage_open(s, 0, -3000, 100);
    stage_run(s, 20, 0u);
    (void)shoot(s, 7, 0, 0, 300, 0, 0);
    stage_run(s, 60, 0u);
    OW_ASSERT_EQ_INT(s->sounds[0x3E], 1); /* it is down */
    OW_ASSERT(s->at[0x3E][2] < 100);
    for (i = 0u; i < sizeof bounce / sizeof bounce[0] * 6u; i++) {
        ow_sim_projectile *const pr =
            &s->sim->projectiles[shoot(s, bounce[i / 6u], 0, -1000, 100, 0, 0) - s->sim->projectiles];
        int32_t speed;
        pr->move.vel[0] = pr->move.vel[1] = 0.0f;
        pr->move.vel[2] = -(float)falls[i % 6u];
        do OW_ASSERT(strstr(heard(s, 0u, 0), "62*") == NULL || pr->move.vel[2] > 0.0f);
        while (pr->move.vel[2] < 0.0f);
        speed = (int32_t)pr->move.vel[2];
        OW_ASSERT_EQ_INT(strncmp(g_text, "62*", 3) == 0, speed > 650);
        if (speed > 650) OW_ASSERT_EQ_INT(atoi(g_text + 3), speed / 12 > 99 ? 99 : speed / 12);
        nearly += speed > 1200 && speed < 1287;
        pr->active = 0;
    }
    OW_ASSERT(nearly > 0); /* a little faster than what is as loud as it gets */
    stage_free(s);
}

/* 0x4A9C17: a cluster grenade whose time is over whistles first. */
static void test_time_is_over(void)
{
    stage *s = stage_new();
    const ow_sim_projectile *pr;
    stage_open(s, 0, 0, 100);
    stage_run(s, 20, 0u);
    pr = shoot(s, 11, 0, -3000, 30000, 900, 0);
    while (pr->ttl > 2) stage_step(s, 0u);
    OW_ASSERT_EQ_INT(s->sounds[0x74], 0);
    (void)heard(s, 0u, 0);
    OW_ASSERT(strncmp(g_text, "74@", 3) == 0 && strstr(g_text, ";/37.0;4f@") != NULL);
    stage_free(s);
}

/* Fires: the two that are nearest to the listener */
static void test_fires(void)
{
    stage *s = stage_new();
    int32_t y[2];
    stage_open(s, 0, -3000, 100);
    stage_run(s, 20, 0u);
    ow_combat_detonate(s->sim, (int)(shoot(s, 18, 0, 3000, 200, 0, 0) - s->sim->projectiles));
    stage_step(s, 0u);
    OW_ASSERT_EQ_INT(s->sounds[0x59], 1);
    stage_run(s, 300, 0u);
    ow_combat_detonate(s->sim, (int)(shoot(s, 18, 0, 0, 200, 0, 0) - s->sim->projectiles));
    ow_combat_detonate(s->sim, (int)(shoot(s, 18, 0, 6000, 200, 0, 0) - s->sim->projectiles));
    (void)heard(s, 0u, 0);
    OW_ASSERT(sscanf(g_text, "59.0@0,%d,%*d;59.1@0,%d,", &y[0], &y[1]) == 2);
    OW_ASSERT_EQ_INT(y[0], 0);
    OW_ASSERT_EQ_INT(y[1], 3000);
    while (ow_combat_get_state(s->sim)->active_napalm_count == 3u) (void)heard(s, 0u, 0); /* the first burns out */
    OW_ASSERT(sscanf(g_text, "59.0@0,%d,%*d;59.1@0,%d,", &y[0], &y[1]) == 2);
    OW_ASSERT_EQ_INT(y[1], 6000);
    while (ow_combat_get_state(s->sim)->active_napalm_count > 0u) (void)heard(s, 0u, 0);
    OW_ASSERT_STREQ(g_text, "/59.0;/59.1");
    OW_ASSERT_STREQ(heard(s, 0u, 0), "");
    /* the nearest comes second, and one that is nearer than the first of them last */
    ow_combat_detonate(s->sim, (int)(shoot(s, 18, 0, 3000, 200, 0, 0) - s->sim->projectiles));
    ow_combat_detonate(s->sim, (int)(shoot(s, 18, 0, 0, 200, 0, 0) - s->sim->projectiles));
    ow_combat_detonate(s->sim, (int)(shoot(s, 18, 0, 1500, 200, 0, 0) - s->sim->projectiles));
    (void)heard(s, 0u, 0);
    OW_ASSERT(sscanf(g_text, "59.0@0,%d,%*d;59.1@0,%d,", &y[0], &y[1]) == 2);
    OW_ASSERT_EQ_INT(y[0], 0);
    OW_ASSERT_EQ_INT(y[1], 1500);
    stage_free(s);
}

/* 0x4A9001: he hears it when a shot of that sort touches him. */
static void test_a_touch(void)
{
    stage *s = stage_new();
    int i;
    stage_open(s, 0, 0, 100);
    stage_run(s, 20, 0u);
    s->sim->players[0].hp = 5000;
    (void)shoot(s, 23, 0, 1500, 130, 0, 2048);
    for (i = 0; i < 100 && strstr(heard(s, 0u, 0), "25@") == NULL; i++) {}
    OW_ASSERT(i > 0 && i < 100);
    stage_free(s);
}

/* ---- the player ----------------------------------------------------------- */

static void test_his_jets_and_his_landing(void)
{
    stage *s = stage_new();
    char want[64];
    int i;
    stage_open(s, 0, 0, 100);
    stage_run(s, 20, 0u);
    OW_ASSERT_STREQ(heard(s, 0u, 0), "");
    for (i = 0; i < 40; i++) { /* again in every update, from where he was before it */
        snprintf(want, sizeof want, "52.1@%d,%d,%d", (int)s->sim->player.pos[0], (int)s->sim->player.pos[1],
                 (int)s->sim->player.pos[2]);
        OW_ASSERT_STREQ(heard(s, OW_SIM_ACT_JUMP, 0), want);
    }
    OW_ASSERT_STREQ(heard(s, 0u, 0), "/52.1");
    while (s->sim->player.grounded == 0) (void)heard(s, 0u, 0);
    OW_ASSERT_EQ_INT(sscanf(g_text, "49.0*%d@", &i), 1);
    OW_ASSERT(i >= 0x23 && i <= 0x63);
    stage_free(s);
}

static void test_his_wings(void)
{
    stage *s = stage_new();
    int warned = 0, i;
    stage_open(s, 0, -3000, 30000);
    s->sim->mission.mission_start = 2; /* he has some */
    stage_run(s, 10, 0u);
    (void)heard(s, OW_SIM_ACT_GLIDER, 0);
    OW_ASSERT_EQ_INT((int)s->sim->players[0].combat.body.glider_active, 1);
    OW_ASSERT(strstr(g_text, "53@") != NULL);
    for (i = 0; i < 400 && warned == 0; i++) /* up, until they hardly hold him */
        warned = strncmp(heard(s, OW_SIM_ACT_FORWARD, 0), "80.0@", 5) == 0;
    OW_ASSERT_EQ_INT(warned, 1);
    (void)heard(s, OW_SIM_ACT_GLIDER, 0);
    OW_ASSERT_EQ_INT((int)s->sim->players[0].combat.body.glider_active, 0);
    OW_ASSERT(strncmp(g_text, "/80;6c@", 7) == 0);
    stage_free(s);

    { /* 0x4314C1: against a wall they burst, and he cries out */
        const small_box wall = {-4000, 4000, 3000, 3400, 0, 40000};
        s = stage_new();
        small_hang(&s->level, SMALL_THINGS, small_solid(&s->level, 0u, wall));
        stage_open(s, 0, -3000, 30000);
        s->sim->mission.mission_start = 2;
        s->sim->players[0].hp = s->sim->players[0].max_hp = 5000;
        stage_run(s, 10, 0u);
        (void)heard(s, OW_SIM_ACT_GLIDER, 0);
        for (i = 0; i < 400 && s->sim->players[0].combat.body.glider_active; i++) (void)heard(s, 0u, 0);
        OW_ASSERT(i < 400);
        OW_ASSERT(strncmp(g_text, "4f@", 3) == 0 && strstr(g_text, ";31@") != NULL);
        stage_free(s);
    }
}

/* 0x47130A: now and then as he stands there, and it does not go on while he walks. */
static void test_as_he_stands(void)
{
    int woman, i, exact = 0;
    for (woman = 0; woman < 2; woman++) {
        stage *s = stage_new();
        const ow_body_state *b = &s->sim->players[0].combat.body;
        stage_open(s, 0, 0, 100);
        s->sim->players[0].combat.gender = s->sim->player.combat.gender = woman;
        for (i = 0; i < 400 && heard(s, 0u, 0)[0] == '\0'; i++) {}
        for (i = 0; strncmp(g_text, "64.1@", 5) == 0; i++) {
            const int32_t before = b->posture_time - 2;
            if (i == 0) OW_ASSERT(before >= (woman ? 60 : 147) && before < (woman ? 62 : 149));
            if (i == 0 && before == (woman ? 60 : 147)) exact++;
            OW_ASSERT(before <= (woman ? 70 : 157));
            (void)heard(s, 0u, 0);
        }
        OW_ASSERT_EQ_INT(i, b->posture_time - 4 == (woman ? 70 : 157) ? 6 : 5);
        OW_ASSERT(strncmp(g_text, ">64.1@", 6) == 0);
        OW_ASSERT_STREQ(heard(s, OW_SIM_ACT_FORWARD, 0), "");
        /* and when he has stood there for long he says something */
        for (i = 0; i < 6000 && strchr(heard(s, 0u, 0), '"') == NULL; i++) {}
        OW_ASSERT(i > 100 && i < 6000);
        stage_free(s);
    }
    OW_ASSERT(exact > 0); /* the first and the last tick of it count */
}

/* A weapon that is empty clicks as long as he pulls, and no weapon at all even
 * when he does not. */
static void test_nothing_to_shoot_with(void)
{
    stage *s = stage_new();
    ow_player_combat_ext *const his = &s->sim->players[0].combat;
    int i;
    stage_open(s, 0, 0, 100);
    stage_run(s, 20, 0u);
    his->weapon_ids[his->active_weapon_slot]  = OW_WEAP_ROCKET_POD;
    his->weapon_ammo[his->active_weapon_slot] = 0;
    s->sim->player.combat = *his;
    OW_ASSERT_STREQ(heard(s, 0u, 0), "");
    for (i = 0; i < 3; i++) OW_ASSERT(strncmp(heard(s, OW_SIM_ACT_FIRE_PRIMARY, 0), "7a*60@0,0,", 10) == 0);
    OW_ASSERT_STREQ(heard(s, 0u, 0), "");
    his->weapon_ids[his->active_weapon_slot] = -1;
    s->sim->player.combat = *his;
    OW_ASSERT(strncmp(heard(s, 0u, 0), "7a*60@0,0,", 10) == 0);
    stage_free(s);
}

/* Whatever he cries or has taken goes along with him. */
static void test_with_him(void)
{
    static const int ids[] = {0x2E, 0x2F, 0x30, 0x31, 0x32, 0x33, 0x63, 0x65, 0x5E};
    stage *s = stage_new();
    const int32_t *const at = s->sim->players[0].pos;
    char want[512];
    size_t i, n = 0u;
    stage_open(s, 0, 0, 100);
    stage_run(s, 20, 0u);
    for (i = 0u; i < sizeof ids / sizeof ids[0]; i++) ow_sound(s->sim, ids[i], 0, OW_SOUND_AS_IT_IS, at);
    (void)heard(s, OW_SIM_ACT_FORWARD, 0);
    for (i = 0u; i < sizeof ids / sizeof ids[0]; i++)
        n += (size_t)snprintf(want + n, sizeof want - n, "%s>%x.0@%d,%d,%d", n > 0u ? ";" : "", (unsigned)ids[i], (int)at[0],
                              (int)at[1], (int)at[2]);
    OW_ASSERT_STREQ(g_text, want);
    stage_free(s);
}

/* First aid, and that his sounds go along with him */
static void take_first_aid(int woman)
{
    const unsigned relief = woman ? 0x5Eu : 0x65u;
    stage *s = stage_new();
    char want[96];
    const int32_t *at = s->sim->players[0].pos;
    stage_open(s, 0, 0, 100);
    s->sim->players[0].combat.gender = s->sim->player.combat.gender = woman;
    stage_run(s, 20, 0u);
    s->sim->players[0].hp = 10;
    asked(s->sim);
    OW_ASSERT_EQ_INT(ow_combat_give_item(s->sim, 0, OW_ITEM_HEALTH), 1);
    snprintf(want, sizeof want, "%x.0@%d,%d,%d;63.0@%d,%d,%d", relief, (int)at[0], (int)at[1], (int)at[2], (int)at[0],
             (int)at[1], (int)at[2]);
    OW_ASSERT_STREQ(asked(s->sim), want);
    (void)heard(s, OW_SIM_ACT_FORWARD, 0);
    snprintf(want, sizeof want, ">63.0@%d,%d,%d;>%x.0@%d,%d,%d", (int)at[0], (int)at[1], (int)at[2], relief, (int)at[0],
             (int)at[1], (int)at[2]);
    OW_ASSERT_STREQ(g_text, want);
    OW_ASSERT_EQ_INT(ow_combat_give_item(s->sim, 0, OW_ITEM_GRENADES), 0); /* he has them all */
    OW_ASSERT_EQ_INT(ow_combat_give_item(s->sim, 0, OW_ITEM_CLOAK), 1);
    snprintf(want, sizeof want, "68@%d,%d,%d", (int)at[0], (int)at[1], (int)at[2]);
    OW_ASSERT(strstr(asked(s->sim), want) != NULL);
    stage_free(s);
}

static void test_what_he_takes(void)
{
    take_first_aid(0);
    take_first_aid(1);
}

/* He dies, again and again until he cries, as half of them do. */
static void dies_crying(stage *s)
{
    ow_sim_remote_player *rp = &s->sim->players[0];
    do {
        rp->hp = 1;
        rp->combat.body.death_timer_4610 = 0;
        (void)ow_combat_apply_player_hit(s->sim, 0, 5, 5, -1, 0.0f, 0.0f, 0.0f);
        (void)heard(s, 0u, 0);
    } while (strstr(g_text, "\"\"") == NULL);
}

/* Shot down high above the ground, he cries until he lies there. */
static void test_he_falls_crying(void)
{
    int woman;
    for (woman = 0; woman < 2; woman++) {
        stage *s = stage_new();
        ow_sim_remote_player *rp = &s->sim->players[0];
        char cry[8], want[64];
        int falls = 0;
        stage_open(s, 0, 0, 30000);
        rp->combat.gender = s->sim->player.combat.gender = woman;
        stage_run(s, 3, 0u);
        dies_crying(s);
        snprintf(cry, sizeof cry, "%x.0@", woman ? 0x2Eu : 0x2Fu);
        OW_ASSERT(strstr(g_text, cry) != NULL);
        while (rp->combat.body.clearance > 0x60) {
            (void)heard(s, 0u, 0);
            snprintf(want, sizeof want, ">%x.0@%d,%d,%d", woman ? 0x2Eu : 0x2Fu, (int)rp->pos[0], (int)rp->pos[1],
                     (int)rp->pos[2]);
            falls += strstr(g_text, want) != NULL;
        }
        OW_ASSERT(falls > 20);
        snprintf(want, sizeof want, "/%x", woman ? 0x2Eu : 0x2Fu);
        if (strstr(g_text, want) == NULL) (void)heard(s, 0u, 0);
        OW_ASSERT(strstr(g_text, want) != NULL);
        stage_free(s);
    }
}

/* When there is nothing below him to lie on, he cries on, even though the mission
 * has been lost by then (0x470CF8). */
static void test_he_falls_for_ever(void)
{
    stage *s = stage_new();
    ow_sim_remote_player *rp = &s->sim->players[0];
    int i;
    stage_open(s, 0, 0, 30000);
    stage_run(s, 3, 0u);
    dies_crying(s);
    for (i = 0; i < 300; i++) {
        const char *first;
        rp->pos[2] = s->sim->player.pos[2] = 30000;
        (void)heard(s, 0u, 0);
        first = strstr(g_text, ">2f.0@"); /* as he falls, and as whatever is with him */
        OW_ASSERT(first != NULL && strstr(first + 1, ">2f.0@") != NULL);
    }
    OW_ASSERT_EQ_INT(rp->combat.body.death_timer_4610, 1);
    OW_ASSERT_EQ_INT(s->sim->mission_result, OW_MISSION_PLAYER_DEAD);
    stage_free(s);
}

/* ---- the frame ------------------------------------------------------------ */

/* Of each sort the nearest one, and of the shredders two */
static void test_who_comes_by(void)
{
    static const uint8_t sorts[] = {0x56, 0x51, 0x75, 0x55, 0x57};
    static const int32_t far_off[3] = {0, 9000, 0}, near_by[3] = {0, 900, 0}, between[3] = {0, 4000, 0};
    static const int32_t even[3] = {0, 0, 0}, sides[2][3] = {{-700, 0, 0}, {700, 0, 0}};
    stage *s = stage_new();
    ow_sim *sim = s->sim;
    char want[64];
    size_t i;
    stage_open(s, 0, 0, 100);
    stage_run(s, 20, 0u);
    OW_ASSERT_STREQ(heard(s, 0u, 1), "");
    for (i = 0u; i < sizeof sorts; i++) {
        ow_sound_near(sim, sorts[i], far_off);
        ow_sound_near(sim, sorts[i], near_by);
        ow_sound_near(sim, sorts[i], between);
        snprintf(want, sizeof want, "%x.1@0,900,0", (unsigned)sorts[i]);
        OW_ASSERT_STREQ(heard(s, 0u, 1), want);
        snprintf(want, sizeof want, "/%x.1", (unsigned)sorts[i]);
        OW_ASSERT_STREQ(heard(s, 0u, 1), want);
        OW_ASSERT_STREQ(heard(s, 0u, 1), "");
    }
    memcpy(sim->ear, even, sizeof sim->ear); /* of two that are as far away it is the first */
    for (i = 0u; i < 2u; i++) ow_sound_near(sim, 0x56, sides[i]);
    for (i = 0u; i < 2u; i++) ow_sound_near(sim, 0x6F, sides[1u - i]);
    OW_ASSERT_STREQ(from_there(sim, NULL), "56.1@-700,0,0;6f.0@700,0,0;6f.1@-700,0,0");
    OW_ASSERT_STREQ(from_there(sim, NULL), "/56.1;/6f.0;/6f.1");
    ow_sound_near(sim, 0x6F, far_off);
    OW_ASSERT_STREQ(heard(s, 0u, 1), "6f.0@0,9000,0");
    ow_sound_near(sim, 0x6F, far_off);
    ow_sound_near(sim, 0x6F, near_by);
    OW_ASSERT_STREQ(heard(s, 0u, 1), "6f.0@0,900,0;6f.1@0,9000,0");
    ow_sound_near(sim, 0x6F, near_by);
    ow_sound_near(sim, 0x6F, far_off);
    ow_sound_near(sim, 0x6F, between);
    ow_sound_near(sim, 0x56, between);
    ow_sound_near(sim, 0x51, between); /* they are heard in their own order */
    OW_ASSERT_STREQ(heard(s, 0u, 1), "56.1@0,4000,0;51.1@0,4000,0;6f.0@0,900,0;6f.1@0,4000,0");
    OW_ASSERT_STREQ(heard(s, 0u, 1), "/56.1;/51.1;/6f.0;/6f.1");
    stage_free(s);
}

/* What is heard from the middle of the world in each level that has something of
 * its own, dry, and with his head under water where that makes a difference */
static void test_the_levels_own(void)
{
    static const struct { const char *level, *dry, *wet; } levels[] = {
        {"anub01", "", NULL},
        {"ANUB04", "77.4*60@-10762,95568,-66447", "77.4@"},
        {"anub05", "77.4*60@-4920,6960,-11596", "77.4@"},
        {"dead01", "81.1@-20032,-23,174", NULL},
        {"dead1m", "81.1@-20032,-23,174", NULL},
        {"dead02", "77.2@0,7868,-37191", "77.2@"},
        {"dead2m", "", NULL},
        {"dead03", "", NULL},
        {"mik01", "59.37@5202,78521,7200", NULL},
        {"oasis01", "87.0*99@2611,29522,400", "87.0*33@2611,29522,400"},
        {"oasis1m", "87.0*99@2611,29522,400", "87.0*33@2611,29522,400"},
        {"rag02", "8e.3@770,42971,36383;8f.2@2321,46460,39572", NULL},
        {"rag04", "81.1@137,-130,19334", NULL},
        {"rag4m", "81.1@56,-83,3334", NULL},
        {"rag06", "81.1@137,-130,19334", NULL},
        {"jug01", "", NULL},
        {"oasis06", "", NULL},
        {"rag03", "", NULL}
    };
    char want[96];
    size_t i;
    for (i = 0u; i < sizeof levels / sizeof levels[0]; i++) {
        stage *s = stage_new();
        const int32_t *ear = s->sim->ear;
        stage_open(s, 0, 0, 100);
        in_level(s, levels[i].level);
        OW_ASSERT_STREQ(heard(s, 0u, 1), levels[i].dry);
        OW_ASSERT_STREQ(heard(s, 0u, 1), levels[i].dry); /* and again in every frame */
        if (levels[i].wet != NULL) {
            s->sim->player.combat.body.in_water = 1u;
            (void)from_there(s->sim, NULL);
            if (levels[i].wet[strlen(levels[i].wet) - 1u] == '@') /* it is where he is */
                snprintf(want, sizeof want, "%s%d,%d,%d", levels[i].wet, (int)ear[0], (int)ear[1], (int)ear[2]);
            else
                snprintf(want, sizeof want, "%s", levels[i].wet);
            OW_ASSERT_STREQ(g_text, want);
        }
        stage_free(s);
    }
}

/* The shaft of dead04 is heard from the nearest of its four walls, as high as the
 * listener is, but not below its foot. */
static void test_the_shaft(void)
{
    static const int32_t walls[4][2] = {{-14524, -5766}, {725, -13872}, {14864, 886}, {3825, 13115}};
    stage *s = stage_new();
    char want[96];
    int i, k;
    stage_open(s, 0, 0, 100);
    in_level(s, "dead04");
    for (i = 0; i < 4; i++)
        for (k = 0; k < 4; k++) {
            const int32_t height = k == 0 ? -20000 : k == 1 ? -17343 : k == 2 ? -17341 : 500;
            const int32_t camera[3] = {walls[i][0], walls[i][1], height};
            snprintf(want, sizeof want, "98.1@-21177,-28369,-48387;95.1@%d,%d,%d", (int)walls[i][0], (int)walls[i][1],
                     (int)(height > -17342 ? height : -17342));
            OW_ASSERT_STREQ(from_there(s->sim, camera), want);
        }
    stage_free(s);
}

/* rag02's generator is not heard low down at the western end, and not at all
 * once it is destroyed. That is where the player is, and not the camera. */
static void test_the_generator(void)
{
    static const struct { int32_t x, z; int is; } where[] = {{-23999, 0, 1}, {-24000, 0, 0}, {-24000, 0x9150, 0}, {-24000, 0x9151, 1}};
    stage *s = stage_new();
    ow_sim *sim = s->sim;
    size_t i;
    stage_open(s, 0, 0, 100);
    in_level(s, "rag02");
    for (i = 0u; i < sizeof where / sizeof where[0]; i++) {
        sim->player.pos[0] = where[i].x;
        sim->player.pos[2] = where[i].z;
        OW_ASSERT_EQ_INT(strstr(from_there(sim, NULL), ";8f.2@2321,46460,39572") != NULL, where[i].is);
        OW_ASSERT_EQ_INT(strstr(g_text, ";/8f") != NULL, i == 1u); /* it ends once */
    }
    asked(sim);
    ow_sound_of_structure_ends(sim, 0x8F); /* another one */
    OW_ASSERT_STREQ(asked(sim), "/8f");
    OW_ASSERT(strncmp(from_there(sim, NULL), "8e.3@", 5) == 0);
    asked(sim);
    ow_sound_of_structure_ends(sim, 0x8E);
    OW_ASSERT_STREQ(asked(sim), "/8e");
    OW_ASSERT_STREQ(from_there(sim, NULL), "/8f");
    OW_ASSERT_STREQ(from_there(sim, NULL), "");
    ow_sounds_reset(sim); /* and in the next mission it stands again */
    OW_ASSERT(strncmp(from_there(sim, NULL), "8e.3@", 5) == 0 && strstr(g_text, ";8f.2@") != NULL);
    stage_free(s);
}

/* The structures of anub02 and dead03 that sound: the nearest one that stands,
 * and nothing when that is not one of the first five of them. Of the others the
 * first fifty are asked. */
static void test_the_structures(void)
{
    static const int32_t sixth[3] = {0, 10010, 0}, half_way[3] = {0, 5000, 0};
    stage *s = stage_new();
    ow_sim *sim = s->sim;
    ow_struct_slot *const slots = sim->structures.slots;
    const char *t;
    int i, n = 0;
    stage_open(s, 0, 0, 100);
    in_level(s, "anub02");
    for (i = 0; i < OW_STRUCT_SLOTS; i++) {
        slots[i].active      = 1u;
        slots[i].sound_id    = i % 2 == 0 ? 0x8B : -1; /* every other one is silent */
        slots[i].heard_at[0] = slots[i].heard_at[2] = 0;
        slots[i].heard_at[1] = 1000 * i;
    }
    sim->structures.count = 13;
    for (i = 0; i < 7; i++) {
        const int32_t camera[3] = {0, 2000 * i + 10, 0};
        char want[32];
        snprintf(want, sizeof want, "8b.1@0,%d,0", 2000 * i);
        OW_ASSERT_STREQ(from_there(sim, camera), i < 5 ? want : i == 5 ? "/8b.1" : "");
    }
    slots[0].active = 0u; /* the sixth is the fifth that stands now */
    OW_ASSERT_STREQ(from_there(sim, sixth), "8b.1@0,10000,0");
    OW_ASSERT_STREQ(from_there(sim, half_way), "8b.1@0,4000,0"); /* of two as near the first */
    /* Anub02's music goes by how many of them stand: a hum around him as long as there are two. */
    sim->mission.atmo_raw.cd_track             = 9;
    sim->mission.atmo_raw.sound_use_special_id = 1;
    ow_music_begin(sim);
    for (n = 6; n >= 0; n--) {
        for (i = 0; i < 7; i++) slots[2 * i].active = i < n;
        (void)from_there(sim, half_way);
        OW_ASSERT_EQ_INT(sim->music.around_now, n >= 2 ? 5 : -1);
        OW_ASSERT_EQ_INT(sim->music.machines, 0); /* counted anew in each frame */
    }
    n = 0;

    in_level(s, "rag02");
    for (i = 0; i < OW_STRUCT_SLOTS; i++) {
        slots[i].active   = 1u;
        slots[i].sound_id = i == 3 ? -1 : 0x8E;
    }
    sim->structures.count = OW_STRUCT_SLOTS;
    for (t = from_there(sim, NULL); (t = strstr(t, "8e.")) != NULL; t++) n++;
    OW_ASSERT_EQ_INT(n, 50 + 1); /* and once from its pipes */
    OW_ASSERT(strstr(g_text, "8e.49@0,50000,0;8e.3@") != NULL && strstr(g_text, "8e.50@") == NULL);
    sim->structures.count = 0;
    stage_free(s);
}

/* What the script sets going: jug01's hum, what is heard at once, oasis6's calls
 * every 400 ticks and no more than twelve times, and dead03's comets far away */
static void test_what_the_script_sets_going(void)
{
    stage *s = stage_new();
    ow_sim *sim = s->sim;
    int calls = 0, first = -1, last = -1, far_away = 0, i;
    stage_open(s, 0, 0, 100);
    in_level(s, "jug01");
    stage_run(s, 20, 0u);
    asked(sim);
    ow_script_effect(sim, 4);
    OW_ASSERT_STREQ(asked(sim), "");
    OW_ASSERT_STREQ(heard(s, 0u, 1), "9f.1@-14721,15939,-8336");
    in_level(s, "rag04");
    asked(sim);
    ow_script_effect(sim, 9);
    ow_script_effect(sim, 16);
    ow_script_effect(sim, 2); /* only the music, and so do these */
    ow_script_effect(sim, 13);
    ow_script_effect(sim, 15);
    OW_ASSERT_STREQ(asked(sim), "92;54;4e");
    OW_ASSERT_STREQ(heard(s, 0u, 1), "81.1@137,-130,19334");

    in_level(s, "oasis06");
    ow_script_effect(sim, 3);
    for (i = 0; i < 3000; i++) {
        const char *t = heard(s, 0u, 1);
        OW_ASSERT(strstr(t, "8a.2@-324,26472,5572") != NULL);
        if (strncmp(t, "82.1@", 5) != 0) {
            OW_ASSERT_EQ_INT(strncmp(t, ">82.1@", 6) == 0, calls > 0);
            continue;
        }
        if (calls++ == 0) first = i;
        last = i;
    }
    OW_ASSERT_EQ_INT(first, 201);
    OW_ASSERT_EQ_INT(calls, 12);
    OW_ASSERT_EQ_INT(last, first * 12);

    in_level(s, "dead03");
    asked(sim);
    ow_script_effect(sim, 14);
    OW_ASSERT_STREQ(asked(sim), "9e@230,-125,37056");
    for (i = 0; i < 1800; i++) far_away += strncmp(heard(s, 0u, 1), "9a@", 3) == 0;
    OW_ASSERT(far_away > 260 && far_away < 420); /* every one to eight frames, and one more */

    in_level(s, "oasis06"); /* more than 400 ticks */
    ow_sound_event(sim, 6);
    sim->clock.dt_ticks = 1;
    sim->sounds.ticks   = 400;
    OW_ASSERT(strstr(from_there(sim, NULL), "82.1@") == NULL);
    OW_ASSERT_EQ_INT(sim->sounds.ticks, 401);
    OW_ASSERT(strncmp(from_there(sim, NULL), "82.1@", 5) == 0);
    OW_ASSERT_EQ_INT(sim->sounds.ticks, 1);
    OW_ASSERT(strncmp(from_there(sim, NULL), ">82.1@", 6) == 0);
    ow_sound_event(sim, 6); /* and from the beginning again */
    OW_ASSERT_EQ_INT(sim->sounds.ticks, 0);
    stage_free(s);
}

/* The lift hums from the update. When it does no more, the frame says so. */
static void test_the_lift_stops(void)
{
    static const int32_t here[3] = {1, 2, 3};
    stage *s = stage_new();
    ow_sim *sim = s->sim;
    stage_open(s, 0, 0, 100);
    in_level(s, "oasis04");
    OW_ASSERT_STREQ(heard(s, 0u, 1), "");
    ow_sound(sim, 0x88, 1, OW_SOUND_AS_IT_IS, here);
    sim->audio_event_count = sim->sounds.updated = 0u;
    ow_sounds_frame(sim);
    OW_ASSERT_EQ_INT((int)ow_sound_text(sim, 1, g_text, sizeof g_text), 0);
    OW_ASSERT_STREQ(heard(s, 0u, 1), "89;/88");
    OW_ASSERT_STREQ(heard(s, 0u, 1), "");
    stage_free(s);
}

/* ---- the game's own tables ------------------------------------------------ */

static void test_the_banks(void)
{
    static const struct { int32_t id, bank, index; } where[] = {{0, 0, 0},     {0x82, 0, 0x82}, {0x83, 4, 0},  {0x86, 4, 3},
                                                                {0x87, 7, 0},  {0x8A, 9, 2},    {0x8C, 11, 1}, {0x8D, 15, 0},
                                                                {0x90, 16, 2}, {0x92, 20, 1},   {0x9E, 24, 11}, {0x9F, 25, 0},
                                                                {0xA3, 28, 3}};
    static const struct { const char *level, *bank; } levels[] = { /* 0x4B63B4, after 0x48B93E */
        {"oasis02", "o2"}, {"OASIS05", "o2"}, {"anub03", "o2"}, {"oasis01", "o5"}, {"oasis1m", "o5"}, {"oasis04", "o7"},
        {"oasis06", "o7"}, {"oasis07", "o7"}, {"dead02", "o7"}, {"dead2m", "o7"},  {"anub01", "a2"},  {"Anub02", "a2"},
        {"rag01", "r1"},   {"rag02", "r2"},   {"rag04", "r6"},  {"rag4m", "r6"},   {"rag06", "r6"},   {"dead03", "d4"},
        {"dead04", "d4"},  {"jug01", "j1"},   {"anub04", "q"},  {"anub05", "q"},   {"jug02", "q"},    {"jug03", "q"}
    };
    int32_t bank, index;
    size_t i;
    for (i = 0u; i < sizeof where / sizeof where[0]; i++) {
        OW_ASSERT(ow_sound_look_up(where[i].id, &bank, &index) != NULL);
        OW_ASSERT_EQ_INT(bank, where[i].bank);
        OW_ASSERT_EQ_INT(index, where[i].index);
    }
    OW_ASSERT(ow_sound_look_up(-1, &bank, &index) == NULL && ow_sound_look_up(0xA4, &bank, &index) == NULL);
    for (i = 0u; i < sizeof levels / sizeof levels[0]; i++) {
        char want[16];
        snprintf(want, sizeof want, "gry/%s.gry", levels[i].bank);
        OW_ASSERT_STREQ(ow_sound_bank(levels[i].level), want);
    }
    OW_ASSERT(ow_sound_bank("mik01") == NULL && ow_sound_bank("dead01") == NULL && ow_sound_bank("") == NULL &&
              ow_sound_bank(NULL) == NULL && ow_sound_bank("anub01andsomuchmore") == NULL);
}

static uint32_t word(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* What is at that address of the program, or NULL */
static const uint8_t *at_address(const uint8_t *exe, size_t size, uint32_t address)
{
    const size_t pe = word(exe + 0x3C);
    const uint8_t *const head = exe + pe, *section = head + 24 + (word(head + 20) & 0xFFFFu);
    const uint32_t base = word(head + 52);
    uint32_t n = word(head + 4) >> 16;
    for (; n > 0u; n--, section += 40)
        if (address >= base + word(section + 12) && address < base + word(section + 12) + word(section + 16)) {
            const size_t at = address - base - word(section + 12) + word(section + 20);
            return at + 8u <= size ? exe + at : NULL;
        }
    return NULL;
}

/* A file's name in the program: jet\jetO3.wav is jet/jeto3 here. */
static int same_name(const uint8_t *his, const char *ours)
{
    for (; *ours != '\0'; his++, ours++) {
        const char c = *his >= 'A' && *his <= 'Z' ? (char)(*his + 32) : *his == '\\' ? '/' : (char)*his;
        if (c != *ours && !(c == '.' && strcmp(ours, ".wav") == 0)) return 0;
    }
    return *his == '\0';
}

/* What a level has at certain places: from beside each of them just that one is
 * heard. The comets come from one of eight, by the second of two draws; the first
 * is for how long it is to the next. */
static void test_the_places(const uint8_t *exe, size_t size)
{
    static const struct { uint32_t address; int32_t count; const char *level, *what; } tables[] = {
        {0x52BD98u, 2, "oasis01", "87.0*99@"}, {0x52BE28u, 7, "mik01", "59.37@"},  {0x52BDBCu, 9, "rag02", "8e.3@"},
        {0x52BD08u, 6, "anub04", "77.4*60@"},  {0x52BCC0u, 6, "anub05", "77.4*60@"}, {0x52BD50u, 1, "rag04", "81.1@"},
        {0x52BD5Cu, 1, "dead01", "81.1@"},     {0x52BD68u, 1, "rag4m", "81.1@"},   {0x52BD74u, 2, "rag06", "91."},
        {0x52BC60u, 8, "dead03", "9a@"}
    };
    stage *s = stage_new();
    ow_sim *sim = s->sim;
    int seen = 0, tries;
    size_t v;
    stage_open(s, 0, 0, 100);
    for (v = 0u; v < sizeof tables / sizeof tables[0]; v++) {
        const uint8_t *const table = at_address(exe, size, tables[v].address);
        int32_t i, at[3];
        char want[64];
        OW_ASSERT(table != NULL);
        in_level(s, tables[v].level);
        for (i = 0; i < tables[v].count && tables[v].what[0] != '9'; i++) {
            for (tries = 0; tries < 3; tries++) at[tries] = (int32_t)word(table + 12 * i + 4 * tries);
            snprintf(want, sizeof want, "%s%d,%d,%d", tables[v].what, (int)at[0], (int)at[1], (int)at[2]);
            at[2] += 5;
            OW_ASSERT(strncmp(from_there(sim, at), want, strlen(want)) == 0);
        }
        if (strcmp(tables[v].what, "91.") == 0) { /* at both of its places, as long as it stands */
            const uint8_t *const other = table + 12;
            sim->structures.count              = 1;
            sim->structures.slots[0].sound_id  = 0x91;
            sim->structures.slots[0].active    = 1u;
            snprintf(want, sizeof want, "91.0@%d,%d,%d;91.1@%d,%d,%d;81.", (int)word(table), (int)word(table + 4),
                     (int)word(table + 8), (int)word(other), (int)word(other + 4), (int)word(other + 8));
            OW_ASSERT(strncmp(from_there(sim, NULL), want, strlen(want)) == 0);
            sim->structures.slots[0].active = 0u;
            OW_ASSERT(strncmp(from_there(sim, NULL), "81.1@", 5) == 0);
            sim->structures.count = 0;
        }
        if (strcmp(tables[v].what, "9a@") != 0) continue;
        OW_ASSERT_STREQ(from_there(sim, NULL), "");
        sim->sounds.comets = 1;
        for (tries = 0; tries < 200; tries++) {
            const uint32_t state = sim->rng_state;
            const int32_t away = (int32_t)(ow_sim_next_rand(sim) & 7u) + 1, which = (int32_t)(ow_sim_next_rand(sim) % 8u);
            const uint32_t after = sim->rng_state;
            sim->rng_state = state;
            for (i = 0; i < 3; i++) at[i] = (int32_t)word(table + 12 * which + 4 * i);
            snprintf(want, sizeof want, "9a@%d,%d,%d", (int)at[0], (int)at[1], (int)at[2]);
            OW_ASSERT_STREQ(from_there(sim, NULL), want);
            OW_ASSERT_EQ_U32(sim->rng_state, after);
            for (i = 0; i < away; i++) OW_ASSERT_STREQ(from_there(sim, NULL), "");
            OW_ASSERT_EQ_U32(sim->rng_state, after);
            seen |= 1 << which;
        }
        OW_ASSERT_EQ_INT(seen, 0xFF);
    }
    stage_free(s);
}

static void test_against_the_program(const ow_vfs *vfs)
{
    static const struct { uint32_t names; int32_t first, count; int she; } voices[] = {
        {0x529B68u, 0, 45, 0}, {0x529AB4u, 0, 45, 1}, {0x529C1Cu, 50, 81, 0}
    };
    static const struct { const char *level; int32_t first, count; } banks[] = {
        {"oasis05", 0x83, 4}, {"oasis01", 0x87, 1}, {"oasis04", 0x88, 3},  {"anub01", 0x8B, 2}, {"rag01", 0x8D, 1},
        {"rag02", 0x8E, 3},   {"rag04", 0x91, 2},   {"dead03", 0x93, 12}, {"jug01", 0x9F, 1},  {"anub05", 0xA0, 4}
    };
    uint8_t *exe = NULL, *raw;
    const uint8_t *p, *name;
    size_t size = 0u, n, v;
    int32_t i, bank, index;
    char file[OW_VOICE_FILE];
    OW_ASSERT_EQ_INT(ow_vfs_read_all(vfs, "outwars.exe", &exe, &size), OW_VFS_OK);
    for (i = 0; i < 0xA4; i++) {
        const ow_sound_info *const sound = ow_sound_look_up(i, &bank, &index);
        float fades;
        p = at_address(exe, size, 0x52BE80u + 24u * (uint32_t)i);
        OW_ASSERT(p != NULL && sound != NULL);
        memcpy(&fades, p + 16, sizeof fades);
        OW_ASSERT_EQ_U32(word(p), (uint32_t)bank | (uint32_t)index << 16);
        OW_ASSERT_EQ_INT((int32_t)word(p + 4), sound->most);
        OW_ASSERT_EQ_INT((int32_t)word(p + 8), sound->near_by);
        OW_ASSERT_EQ_INT((int32_t)word(p + 12), -1);
        OW_ASSERT(fades == (float)((double)sound->fades / 100.0));
    }
    for (v = 0u; v < sizeof banks / sizeof banks[0]; v++) { /* a bank says its number and how many it has */
        raw = NULL;
        OW_ASSERT_EQ_INT(ow_vfs_read_all(vfs, ow_sound_bank(banks[v].level), &raw, &n), OW_VFS_OK);
        OW_ASSERT(ow_sound_look_up(banks[v].first, &bank, &index) != NULL && index == 0);
        OW_ASSERT_EQ_U32(word(raw + 4), (uint32_t)bank | (uint32_t)banks[v].count << 16);
        ow_vfs_free(raw);
    }
    for (v = 0u; v < sizeof voices / sizeof voices[0]; v++)
        for (i = 0; i < voices[v].count; i++) {
            p = at_address(exe, size, voices[v].names + 4u * (uint32_t)i);
            name = p != NULL ? at_address(exe, size, word(p)) : NULL;
            OW_ASSERT(name != NULL && ow_voice_file(voices[v].first + i, voices[v].she, file));
            OW_ASSERT(same_name(name, file + 7)); /* without voices/ */
            raw = NULL;
            OW_ASSERT_EQ_INT(ow_vfs_read_all(vfs, file, &raw, &n), OW_VFS_OK);
            ow_vfs_free(raw);
        }
    test_the_places(exe, size);
    ow_vfs_free(exe);
}

/* ---- the mixer ------------------------------------------------------------ */

#if defined(OW_STANDALONE_HAVE_AUDIO) && OW_STANDALONE_HAVE_AUDIO
/* what the mixer makes in a thirtieth of a second, and in a three hundredth */
enum { FRAMES = OW_AUDIO_MIX_RATE / 30u, FEW = OW_AUDIO_MIX_RATE / 300u };

static ow_audio_ctx *g_audio;
static ow_audio_bridge *g_bridge;

/* A thirtieth of a second goes by. Returns how many channels play. */
static int plays(ow_sim *sim, int frames)
{
    static float mixed[2 * FRAMES];
    (void)ow_audio_bridge_sync(g_bridge, sim, g_audio, 33u);
    while (frames-- > 0) ow_audio_mix_frames(g_audio, mixed, FRAMES);
    return 20 - ow_audio_available_channels(g_audio);
}

/* ---- a small folder of files, all made up ---------------------------------- */

enum { RATE = 22050, TONES = 256, VOICES = 24 };

static void put16(uint8_t *at, uint32_t v) { at[0] = (uint8_t)v; at[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *at, uint32_t v) { put16(at, v); put16(at + 2, v >> 16); }

/* A bank (.gry) of TONES sounds, which are all the same second of a square wave */
static uint8_t *made_up_bank(size_t *size)
{
    const uint32_t bytes = RATE * 2u;
    uint8_t *raw = (uint8_t *)calloc(1u, 12u + TONES * 20u + 1u + 24u + 8u + bytes + 4u), *at = raw + 12;
    uint32_t i;
    if (raw == NULL) return NULL;
    put32(raw, OW_GRY_MAGIC);
    put16(raw + 6, TONES);
    put16(raw + 8, TONES);
    put16(raw + 10, 1u);
    for (i = 0u; i < TONES; i++, at += 20) { /* the sound, and the one wave that it has */
        put16(at, 32767u);
        put16(at + 4, 1u);
        put16(at + 8, 32767u);
        put16(at + 12, 60u);
    }
    at += 1u + 8u;
    put16(at, 1u);
    put16(at + 2, 1u);
    put32(at + 4, RATE);
    put32(at + 8, bytes);
    put16(at + 12, 2u);
    put16(at + 14, 16u);
    put32(at + 20, bytes);
    at += 24;
    for (i = 0u; i < RATE; i++, at += 2) put16(at, i / 50u % 2u ? 0xE000u : 0x2000u);
    put32(at, OW_GRY_FOOTER);
    *size = (size_t)(at + 4 - raw);
    return raw;
}

/* How long a made-up voice is, by its name */
static uint32_t made_up_length(const char *file)
{
    uint32_t sum = 0u;
    while (*file != '\0') sum = sum * 31u + (uint8_t)*file++;
    return 200u + sum % 301u;
}

static uint8_t *made_up_voice(const char *file, size_t *size)
{
    const uint32_t bytes = made_up_length(file) * 2u;
    uint8_t *raw = (uint8_t *)calloc(1u, 44u + bytes);
    if (raw == NULL) return NULL;
    memcpy(raw, "RIFF\0\0\0\0WAVEfmt \20\0\0\0\1\0\1\0", 24u);
    put32(raw + 4, 36u + bytes);
    put32(raw + 24, RATE);
    put32(raw + 28, RATE * 2u);
    put16(raw + 32, 2u);
    put16(raw + 34, 16u);
    memcpy(raw + 36, "data", 4u);
    put32(raw + 40, bytes);
    memset(raw + 44, 0x10, bytes);
    *size = 44u + bytes;
    return raw;
}

/* What jug01 has beside the disc, and two of the menus' pieces. All of it is one and the same sample. */
static const char *const MUSIC[4] = {"music/jm1_15l.wav", "music/hydrnamb.wav", "music/sfmshell.wav", "music/spshell.wav"};

static int folder_lists(void *none, ow_vfs_virtual_enum_cb each, void *user)
{
    char file[OW_VOICE_FILE];
    ow_vfs_virtual_entry e = {"gry/oc.gry", 1u, 0};
    int i;
    (void)none;
    if (each(&e, user) != 0) return OW_VFS_ERR_INVALID;
    for (i = 0; i < 4; i++) {
        e.rel_path = MUSIC[i];
        if (each(&e, user) != 0) return OW_VFS_ERR_INVALID;
    }
    e.rel_path = file;
    for (i = 0; i < 2 * VOICES; i++)
        if (!ow_voice_file(i / 2, i % 2, file) || each(&e, user) != 0) return OW_VFS_ERR_INVALID;
    return OW_VFS_OK;
}

static int folder_reads(void *none, const char *name, uint8_t **data, size_t *size)
{
    (void)none;
    *data = strcmp(name, "gry/oc.gry") == 0 ? made_up_bank(size) : made_up_voice(name, size);
    return *data != NULL ? OW_VFS_OK : OW_VFS_ERR_NOMEM;
}

/* The bridge asks one mixer. The other one is told by hand what the first should have heard. */
typedef struct pair {
    ow_vfs          *vfs;
    ow_audio_ctx    *asked, *told;
    ow_audio_bridge *bridge;
    stage           *s;
    int              differ; /* how often they have not played the same */
} pair;

static void pair_begins(pair *p)
{
    static const ow_vfs_virtual_backend folder = {"made up", folder_lists, folder_reads, NULL};
    ow_audio_config cfg;
    p->differ = 0;
    p->s      = stage_new();
    stage_open(p->s, 0, 0, 100);
    OW_ASSERT_EQ_INT(ow_vfs_mount_virtual(&p->vfs, &folder, NULL, "made up", NULL), OW_VFS_OK);
    ow_audio_config_defaults(&cfg);
    cfg.vfs         = p->vfs;
    cfg.open_device = 0;
    OW_ASSERT_EQ_INT(ow_audio_create(&p->asked, &cfg), 0);
    OW_ASSERT_EQ_INT(ow_audio_create(&p->told, &cfg), 0);
    OW_ASSERT_EQ_INT(ow_audio_load_gry_bank(p->told, 0u, "gry/oc.gry"), 0);
    OW_ASSERT_EQ_INT(ow_audio_bridge_init(&p->bridge), 0);
    OW_ASSERT_EQ_INT(ow_audio_bridge_on_mission_load(p->bridge, p->s->sim, p->asked), 0);
    asked(p->s->sim);
    g_audio  = p->asked;
    g_bridge = p->bridge;
}

static void pair_ends(pair *p)
{
    ow_audio_bridge_shutdown(p->bridge);
    ow_audio_destroy(p->asked);
    ow_audio_destroy(p->told);
    ow_vfs_unmount(p->vfs);
    stage_free(p->s);
}

/* The camera looks where it looks, and the bridge hands on what has been asked for. */
static void pair_goes_on(pair *p)
{
    ow_p3_listener ear;
    int32_t at[3], axes[9], k;
    memset(&ear, 0, sizeof ear);
    ow_sim_camera(p->s->sim, at, axes);
    for (k = 0; k < 3; k++) {
        ear.offset[k]    = -at[k];
        ear.basis[k]     = axes[k];      /* to the right, */
        ear.basis[3 + k] = -axes[6 + k]; /* down, */
        ear.basis[6 + k] = axes[3 + k];  /* and ahead */
    }
    ear.master_vol = 65534;
    ow_audio_refresh_listener(p->told, &ear);
    (void)ow_audio_bridge_sync(p->bridge, p->s->sim, p->asked, 33u);
}

/* A thirtieth of a second of a mixer: how loud it is on the left (0) and on the right */
static void listens(ow_audio_ctx *audio, float mixed[2 * FRAMES], double loud[2])
{
    int i;
    ow_audio_mix_frames(audio, mixed, FRAMES);
    loud[0] = loud[1] = 0.0;
    for (i = 0; i < 2 * FRAMES; i++) loud[i % 2] += fabs((double)mixed[i]);
}

/* Both should play the same. Returns how loud that is. */
static double pair_plays(pair *p)
{
    static float one[2 * FRAMES], other[2 * FRAMES];
    double loud[2];
    listens(p->told, other, loud);
    listens(p->asked, one, loud);
    p->differ += memcmp(one, other, sizeof one) != 0;
    return loud[0] + loud[1];
}

static ow_p3_sound_packet by_hand(int32_t id, int32_t who, int32_t loud, const int32_t pos[3])
{
    ow_p3_sound_packet pkt;
    int32_t bank = 0, index = 0;
    const ow_sound_info *const sound = ow_sound_look_up(id, &bank, &index);
    memset(&pkt, 0, sizeof pkt);
    pkt.bank_sfx_id = index << 16 | bank;
    pkt.key         = who;
    pkt.vol_pct     = loud;
    pkt.min_dist    = id == 0x77 ? 1 : sound->near_by;
    pkt.max_dist    = id == 0x77 ? 1100 : -1;
    pkt.scale_f32   = (float)((double)sound->fades / 100.0);
    pkt.has_pos     = pos != NULL;
    if (pos != NULL) memcpy(pkt.pos, pos, sizeof pkt.pos);
    return pkt;
}

/* Which sound, whose, how loud and where: that is what the mixer is told. */
static void test_what_the_mixer_gets(void)
{
    static const struct {
        int32_t id, who, loud, at[3];
    } asks[] = {{0x41, 3, 67, {100, 1900, 40}}, {0x41, 4, OW_SOUND_AS_IT_IS, {-2500, 300, 100}}, {0x48, OW_SOUND_NOBODY, 99, {900, 90, 0}},
                {0x77, 5, 60, {40, 500, 100}},  {0x2C, 6, 0x21, {0, -3000, 200}},                {0x22, 40, OW_SOUND_AS_IT_IS, {10, 10, 90}}};
    static const int32_t there[3] = {2200, -90, 700};
    enum { ASKS = sizeof asks / sizeof asks[0] };
    ow_p3_sound_packet pkt;
    double was = 0.0, is = 0.0;
    pair p;
    ow_sim *sim;
    int i;
    pair_begins(&p);
    sim = p.s->sim;
    for (i = 0; i < ASKS; i++) {
        ow_sound(sim, asks[i].id, asks[i].who, asks[i].loud, asks[i].at);
        pair_goes_on(&p);
        pkt            = by_hand(asks[i].id, asks[i].who, asks[i].loud, asks[i].at);
        pkt.logical_ch = i;
        OW_ASSERT(ow_audio_start_packet(p.told, &pkt) != 0);
        is = pair_plays(&p);
        OW_ASSERT(is > 0.0 && is != was);
        was = is;
    }
    ow_sound(sim, 0x54, OW_SOUND_NOBODY, OW_SOUND_AS_IT_IS, NULL); /* everywhere */
    pair_goes_on(&p);
    pkt            = by_hand(0x54, OW_SOUND_NOBODY, OW_SOUND_AS_IT_IS, NULL);
    pkt.logical_ch = ASKS;
    OW_ASSERT(ow_audio_start_packet(p.told, &pkt) != 0);
    OW_ASSERT(pair_plays(&p) > was);

    ow_sound_along(sim, 0x41, 4, there); /* one goes, */
    pair_goes_on(&p);
    pkt = by_hand(0x41, 4, OW_SOUND_AS_IT_IS, there);
    ow_audio_update_packet(p.told, &pkt);
    (void)pair_plays(&p);
    ow_sound(sim, 0x41, 3, 20, there); /* another begins again and only goes, */
    pair_goes_on(&p);
    pkt = by_hand(0x41, 3, 20, there);
    ow_audio_update_packet(p.told, &pkt);
    (void)pair_plays(&p);
    sim->camera.pos[0] += 500; /* and so does the camera */
    sim->camera.pos[2] -= 900;
    pair_goes_on(&p);
    (void)pair_plays(&p);

    ow_sound_end(sim, 0x41, 4);
    pair_goes_on(&p);
    pkt = by_hand(0x41, 4, OW_SOUND_AS_IT_IS, NULL);
    ow_audio_stop_packet(p.told, &pkt);
    (void)pair_plays(&p);
    OW_ASSERT_EQ_INT(20 - ow_audio_available_channels(p.asked), ASKS);
    OW_ASSERT_EQ_INT(p.differ, 0);
    pair_ends(&p);
}

/* What is near is louder than what is far, and what is on the right is on the right. */
static void test_near_and_right(void)
{
    static float mixed[2 * FRAMES];
    double was = 1e9, loud[2];
    pair p;
    ow_sim *sim;
    int32_t at[3], axes[9], pos[3], away, k;
    pair_begins(&p);
    sim = p.s->sim;
    ow_sim_camera(sim, at, axes);
    for (away = 400; away <= 25600; away *= 4) {
        for (k = 0; k < 3; k++) pos[k] = at[k] + axes[3 + k] * away / 4096;
        ow_sound(sim, 0x41, 1, OW_SOUND_AS_IT_IS, pos);
        pair_goes_on(&p);
        listens(p.asked, mixed, loud);
        OW_ASSERT(loud[0] + loud[1] < was);
        was = loud[0] + loud[1];
        ow_sound_end(sim, 0x41, 1);
    }
    for (k = 0; k < 2; k++) {
        for (away = 0; away < 3; away++) pos[away] = at[away] + (k ? 1 : -1) * axes[away] * 2000 / 4096;
        ow_sound(sim, 0x41, 2, OW_SOUND_AS_IT_IS, pos);
        pair_goes_on(&p);
        listens(p.asked, mixed, loud);
        OW_ASSERT(loud[k] > loud[1 - k]);
        ow_sound_end(sim, 0x41, 2);
    }
    pair_ends(&p);
}

/* As many of each as the table says, and twenty of all. */
static void test_how_many_at_once(void)
{
    static const int32_t here[3] = {0, 100, 100};
    int32_t bank, index, id, i;
    pair p;
    ow_sim *sim;
    pair_begins(&p);
    sim = p.s->sim;
    for (id = 0; id < 0xA4; id++) {
        const ow_sound_info *const sound = ow_sound_look_up(id, &bank, &index);
        if (sound == NULL || bank != 0) continue;
        for (i = 0; i < sound->most + 2; i++) ow_sound(sim, id, i % 2 ? i : OW_SOUND_NOBODY, OW_SOUND_AS_IT_IS, here);
        OW_ASSERT_EQ_INT(plays(sim, 0), sound->most);
        ow_audio_bridge_quiet(p.bridge, p.asked);
        OW_ASSERT_EQ_INT(plays(sim, 0), 0);
    }
    for (i = 0; i < 7; i++) ow_sound(sim, 0x22, i, OW_SOUND_AS_IT_IS, here);
    for (i = 0; i < 9; i++) ow_sound(sim, 0x41, i, OW_SOUND_AS_IT_IS, here);
    for (i = 0; i < 3; i++) ow_sound(sim, 0x7A, i, OW_SOUND_AS_IT_IS, here);
    for (i = 0; i < 3; i++) ow_sound(sim, 0x24, i, OW_SOUND_AS_IT_IS, here);
    OW_ASSERT_EQ_INT(plays(sim, 0), 20);
    ow_sound(sim, 0x54, OW_SOUND_NOBODY, OW_SOUND_AS_IT_IS, NULL); /* there is no room, */
    ow_sound_end(sim, 0x41, 3);
    OW_ASSERT_EQ_INT(plays(sim, 0), 19);
    ow_sound(sim, 0x54, OW_SOUND_NOBODY, OW_SOUND_AS_IT_IS, NULL); /* and now there is */
    OW_ASSERT_EQ_INT(plays(sim, 0), 20);
    ow_sound_end(sim, 0x22, OW_SOUND_NOBODY);
    OW_ASSERT_EQ_INT(plays(sim, 0), 13);
    for (i = 0; i < 40; i++) (void)plays(sim, 1); /* a second later they are over */
    OW_ASSERT_EQ_INT(plays(sim, 0), 0);
    for (i = 0; i < 20; i++) ow_sound(sim, 0x41, i, OW_SOUND_AS_IT_IS, here);
    OW_ASSERT_EQ_INT(plays(sim, 0), 9);

    /* Deep down in oasis02 nothing burns. */
    ow_audio_bridge_quiet(p.bridge, p.asked);
    in_level(p.s, "oasis02");
    sim->player.pos[2] = -1300;
    ow_sound(sim, 0x49, 0, OW_SOUND_AS_IT_IS, here);
    OW_ASSERT_EQ_INT(plays(sim, 0), 0);
    sim->player.pos[2] = -1299;
    ow_sound(sim, 0x49, 0, OW_SOUND_AS_IT_IS, here);
    OW_ASSERT_EQ_INT(plays(sim, 0), 1);
    pair_ends(&p);
}

/* What plays beside the sounds is what the mission's music says (ow_music.h), as
 * loud as that. The disc is not there. */
static void test_the_music(void)
{
    static float mixed[2 * FRAMES];
    const float sample = 0x1010 / 32768.0f;
    double loud[2];
    pair p;
    ow_sim *sim;
    int i, frame, alone = 0, still = 0;
    pair_begins(&p);
    sim = p.s->sim;
    sim->mission.atmo_raw.cd_track             = 0x13;
    sim->mission.atmo_raw.sound_use_special_id = 1;
    ow_music_begin(sim);
    OW_ASSERT_EQ_INT(ow_audio_bridge_on_mission_load(p.bridge, sim, p.asked), 0);
    OW_ASSERT_EQ_INT(ow_audio_file_is_playing(p.asked, OW_AUDIO_FILE_MUSIC), 0);
    for (frame = 0; frame < 300; frame++) {
        const ow_music *const m = &sim->music;
        const int fight = frame >= 100 && frame < 200;
        float want = 0.0f, off = 0.0f;
        sim->clock.dt_ticks = 2;
        sim->sim_time_us += 33333u;
        sim->music.big = (uint8_t)fight; /* a berserker */
        ow_sounds_frame(sim);
        pair_goes_on(&p);
        listens(p.asked, mixed, loud);
        OW_ASSERT_EQ_INT(ow_audio_file_is_playing(p.asked, OW_AUDIO_FILE_MUSIC), m->now == OW_MUSIC_CALM);
        OW_ASSERT_EQ_INT(ow_audio_file_is_playing(p.asked, OW_AUDIO_FILE_AROUND), 1);
        if (m->now == OW_MUSIC_CALM) want += 0.7f * sample * (float)m->file_loud / 127.0f;
        want += 0.7f * sample * (float)m->around_loud / 127.0f;
        for (i = 0; i < 2 * FRAMES; i++) off = fmaxf(off, fabsf(mixed[i] - want));
        if (frame > 0 && still && plays(sim, 0) == 0) { /* nothing else is heard, nor what a filter has left of it */
            OW_ASSERT(off < 2e-3f);
            alone++;
        }
        still = plays(sim, 0) == 0;
        if (frame == 90 || frame == 290) OW_ASSERT(m->now == OW_MUSIC_CALM && m->file_loud > 60);
        if (frame == 190) OW_ASSERT_EQ_INT(m->now, OW_MUSIC_FIGHT);
    }
    OW_ASSERT(alone > 200);

    /* The mission is over, while something still sounds. The menus have pieces of their own, which are 69 of 127
     * loud, and nothing around them. */
    ow_sound(sim, 0x41, 0, OW_SOUND_AS_IT_IS, NULL);
    (void)ow_audio_bridge_sync(p.bridge, sim, p.asked, 33u);
    for (frame = 0; frame < 60; frame++) {
        const int32_t wants = frame < 20 ? OW_MUSIC_MENU : frame < 40 ? OW_MUSIC_BRIEFING : OW_MUSIC_SILENCE;
        const float want    = wants != OW_MUSIC_SILENCE ? 0.7f * sample * 69.0f / 127.0f : 0.0f;
        float off = 0.0f;
        const uint32_t starts = sim->music.file_starts;
        ow_music_menu(sim, wants);
        OW_ASSERT_EQ_U32(sim->music.file_starts - starts, frame == 0 || frame == 20);
        ow_audio_bridge_menu(p.bridge, sim, p.asked, 33u);
        listens(p.asked, mixed, loud);
        for (i = frame % 20 == 0 ? 200 : 0; i < 2 * FRAMES; i++) off = fmaxf(off, fabsf(mixed[i] - want)); /* once it has begun */
        OW_ASSERT(off < 2e-3f);
        OW_ASSERT_EQ_INT(ow_audio_file_is_playing(p.asked, OW_AUDIO_FILE_MUSIC), wants != OW_MUSIC_SILENCE);
        OW_ASSERT_EQ_INT(ow_audio_file_is_playing(p.asked, OW_AUDIO_FILE_AROUND), 0);
    }
    /* All of it can be turned down. */
    ow_music_menu(sim, OW_MUSIC_MENU);
    ow_audio_bridge_menu(p.bridge, sim, p.asked, 33u);
    for (i = 0; i < 3; i++) {
        ow_audio_set_loud(p.asked, 0.5f * (float)(i + 1));
        listens(p.asked, mixed, loud);
        OW_ASSERT(fabsf(mixed[FRAMES] - (i == 0 ? 0.5f : 1.0f) * 0.7f * sample * 69.0f / 127.0f) < 1e-3f);
    }
    ow_music_menu(sim, OW_MUSIC_SILENCE);
    /* They click, once more when that is over. */
    for (i = 0; i < 2; i++) {
        ow_sound(sim, 0x7A, OW_SOUND_NOBODY, OW_SOUND_AS_IT_IS, NULL);
        ow_audio_bridge_menu(p.bridge, sim, p.asked, 33u);
        listens(p.asked, mixed, loud);
        OW_ASSERT(loud[0] > 100.0 && loud[1] > 100.0);
        for (frame = 0; frame < 40; frame++) ow_audio_mix_frames(p.asked, mixed, FRAMES);
        ow_audio_bridge_menu(p.bridge, sim, p.asked, 33u);
        listens(p.asked, mixed, loud);
        OW_ASSERT(loud[0] + loud[1] == 0.0);
    }
    /* The same mission once more: its music begins anew. */
    for (i = 0; i < 2; i++) {
        ow_music_begin(sim);
        if (i > 0) {
            OW_ASSERT_EQ_INT(ow_audio_bridge_on_mission_load(p.bridge, sim, p.asked), 0);
            OW_ASSERT(!ow_audio_file_is_playing(p.asked, OW_AUDIO_FILE_MUSIC) && !ow_audio_file_is_playing(p.asked, OW_AUDIO_FILE_AROUND));
        }
        ow_sounds_frame(sim);
        pair_goes_on(&p);
        OW_ASSERT(ow_audio_file_is_playing(p.asked, OW_AUDIO_FILE_MUSIC) && ow_audio_file_is_playing(p.asked, OW_AUDIO_FILE_AROUND));
    }
    /* A menu ends what the mission has left, and that again when he comes back to it. */
    ow_sound(sim, 0x41, 0, OW_SOUND_AS_IT_IS, NULL);
    pair_goes_on(&p);
    ow_music_menu(sim, OW_MUSIC_SILENCE);
    ow_audio_bridge_menu(p.bridge, sim, p.asked, 33u);
    listens(p.asked, mixed, loud);
    OW_ASSERT(loud[0] + loud[1] == 0.0);

    /* The three sounds that go with a change are as loud as the music, and nothing after them. */
    for (i = 0; i < 4; i++) {
        double as_ever = i == 1 ? 0x7777 / 65534.0 : i == 2 ? 0.25 : 1.0;
        static double first;
        if (i == 1 || i == 2)
            ow_sound_of_music(sim, 0x5D, i == 1 ? 0x7777 : 0x3FFF);
        else
            ow_sound(sim, 0x5D, OW_SOUND_NOBODY, OW_SOUND_AS_IT_IS, NULL);
        ow_audio_bridge_menu(p.bridge, sim, p.asked, 33u);
        listens(p.asked, mixed, loud);
        if (i == 0) first = loud[0];
        OW_ASSERT(loud[0] > 50.0 && fabs(loud[0] / first - as_ever) < 0.01);
        ow_audio_bridge_quiet(p.bridge, p.asked);
    }
    pair_ends(&p);
}

/* The folder can come after the mixer, and be another one later. What has played from it ends with it. */
static void test_another_folder(void)
{
    static float mixed[2 * FRAMES];
    char file[OW_VOICE_FILE];
    double loud[2];
    ow_audio_ctx *audio = NULL;
    ow_audio_config cfg;
    pair p;
    int i, k;
    pair_begins(&p);
    (void)ow_voice_file(0, 0, file);
    ow_audio_config_defaults(&cfg);
    cfg.open_device = 0;
    OW_ASSERT_EQ_INT(ow_audio_create(&audio, &cfg), 0);
    for (i = 0; i < 4; i++) {
        const int there = i % 2;
        ow_audio_set_vfs(audio, there ? p.vfs : NULL);
        OW_ASSERT_EQ_INT(ow_audio_file_is_playing(audio, OW_AUDIO_FILE_MUSIC), 0);
        OW_ASSERT(ow_audio_get_gry_bank(audio, 0u) == NULL && ow_audio_voice_is_done(audio));
        listens(audio, mixed, loud);
        OW_ASSERT(loud[0] + loud[1] == 0.0);
        OW_ASSERT_EQ_INT(ow_audio_load_gry_bank(audio, 0u, "gry/oc.gry"), there ? 0 : -1);
        for (k = 0; k < OW_AUDIO_FILES; k++) {
            OW_ASSERT_EQ_INT(ow_audio_file_play(audio, (ow_audio_file)k, MUSIC[k], 1), there ? 0 : -1);
            ow_audio_file_loud(audio, (ow_audio_file)k, 1.0f);
        }
        OW_ASSERT_EQ_INT(ow_audio_voice_load(audio, file, 600) == 0, there);
        listens(audio, mixed, loud);
        OW_ASSERT((loud[0] > 1.0) == there);
        if (there) OW_ASSERT_EQ_INT(ow_audio_voice_play(audio, 600), 0);
        OW_ASSERT_EQ_INT(ow_audio_voice_is_done(audio), !there);
    }
    ow_audio_destroy(audio);
    pair_ends(&p);
}

/* A three hundredth of a second goes by. Which voice is heard, by its length: 0 for none. */
static uint32_t speaks(ow_sim *sim)
{
    static float mixed[2 * FEW];
    const ow_sound_buffer *voice;
    ow_audio_mix_frames(g_audio, mixed, FEW);
    (void)ow_audio_bridge_sync(g_bridge, sim, g_audio, 3u);
    voice = ow_audio_get_voice_buffer(g_audio, 600);
    return voice != NULL && !ow_audio_voice_is_done(g_audio) ? voice->frame_count : 0u;
}

static uint32_t as_long(int32_t number, int she)
{
    char file[OW_VOICE_FILE];
    (void)ow_voice_file(number, she, file);
    return (uint32_t)(((uint64_t)made_up_length(file) * OW_AUDIO_MIX_RATE + RATE - 1u) / RATE);
}

/* The right one speaks, one after the other, and of too many the last sixteen. */
static void test_who_speaks(void)
{
    uint32_t heard_now, last, left;
    int32_t she, i, gap;
    pair p;
    ow_sim *sim;
    pair_begins(&p);
    sim = p.s->sim;
    for (she = 0; she < 2; she++) {
        sim->player.combat.gender = she;
        for (i = 0; i < VOICES; i++) ow_sound_voice(sim, i);
        last = left = 0u;
        i = VOICES - 16;
        for (gap = 0; gap < 5 && i <= VOICES;) {
            heard_now = speaks(sim);
            gap       = heard_now != 0u ? 0 : gap + 1;
            if (heard_now == 0u || (heard_now == last && left > FEW)) {
                left = left > FEW ? left - FEW : 0u;
                continue;
            }
            OW_ASSERT(i < VOICES);
            OW_ASSERT(heard_now + 2u >= as_long(i, she) && heard_now <= as_long(i, she) + 2u);
            last = left = heard_now;
            i++;
        }
        OW_ASSERT_EQ_INT(i, VOICES);
        OW_ASSERT(ow_audio_get_voice_buffer(p.asked, 600) == NULL);
    }
    ow_sound_voice(sim, 3);
    ow_sound_voice(sim, 4);
    OW_ASSERT(speaks(sim) != 0u);
    ow_sound_hush(sim);
    for (i = 0; i < 20; i++) OW_ASSERT_EQ_INT(speaks(sim), 0u);
    OW_ASSERT(ow_audio_get_voice_buffer(p.asked, 600) == NULL);
    ow_sound_voice(sim, 5);
    OW_ASSERT(speaks(sim) != 0u);
    { /* It is heard straight ahead, wherever he is: 0.7 of it on each side */
        const ow_sound_buffer *const voice = ow_audio_get_voice_buffer(g_audio, 600);
        float mixed[2 * FEW], most = 0.0f, off = 0.0f;
        ow_audio_mix_frames(g_audio, mixed, FEW);
        for (i = 0; i < FEW; i++) {
            const float want = 0.7f * voice->samples[voice->channels * i];
            most = fmaxf(most, fabsf(want));
            off  = fmaxf(off, fmaxf(fabsf(mixed[2 * i] - want), fabsf(mixed[2 * i + 1] - want)));
        }
        OW_ASSERT(most > 0.01f);
        OW_ASSERT(off < 1e-5f);
    }
    pair_ends(&p);
}

/* A thirtieth of a second of the mission's music, which should be what the other mixer plays */
static float the_disc_goes_on(ow_sim *sim, ow_audio_ctx *audio, ow_audio_bridge *bridge, ow_audio_ctx *other)
{
    static float one[2 * FRAMES], two[2 * FRAMES];
    float off = 0.0f;
    int i;
    sim->clock.dt_ticks = 2;
    sim->sim_time_us += 33333u;
    ow_music_frame(sim);
    sim->audio_event_count = 0u;
    (void)ow_audio_bridge_sync(bridge, sim, audio, 33u);
    ow_audio_mix_frames(audio, one, FRAMES);
    ow_audio_mix_frames(other, two, FRAMES);
    for (i = 0; i < 2 * FRAMES; i++) off = fmaxf(off, fabsf(one[i] - two[i]));
    return off;
}

/* The mission's piece of the disc from its beginning to its end, as loud as the music says */
static void test_the_disc(const ow_vfs *vfs)
{
    ow_audio_config cfg;
    ow_audio_ctx *audio = NULL, *other = NULL;
    ow_audio_bridge *bridge = NULL;
    stage *s = stage_new();
    ow_sim *sim = s->sim;
    int i;
    stage_open(s, 0, 0, 100);
    ow_audio_config_defaults(&cfg);
    cfg.vfs         = vfs;
    cfg.open_device = 0;
    OW_ASSERT_EQ_INT(ow_audio_create(&audio, &cfg), 0);
    OW_ASSERT_EQ_INT(ow_audio_create(&other, &cfg), 0);
    OW_ASSERT_EQ_INT(ow_audio_bridge_init(&bridge), 0);
    OW_ASSERT_EQ_INT(ow_audio_cd_command(other, OW_CD_CMD_OPEN, 0), 0);

    /* jug03 has nothing else: track 26, 127 of 127 loud. */
    sim->mission.atmo_raw.cd_track             = 0x15;
    sim->mission.atmo_raw.sound_use_special_id = 1;
    ow_music_begin(sim);
    OW_ASSERT_EQ_INT(ow_audio_bridge_on_mission_load(bridge, sim, audio), 0);
    OW_ASSERT_EQ_INT(ow_audio_disc_play(other, 26, 0u, 0u), 0);
    ow_audio_disc_loud(other, 30583.0f / 65535.0f);
    for (i = 0; i < 40; i++) OW_ASSERT(the_disc_goes_on(sim, audio, bridge, other) < 1e-6f);
    /* Now it is to end after its first second, and nobody looks whether it has, to begin it again. */
    sim->music.disc_to = 26u | 1u << 16;
    sim->music.looks   = 0u;
    sim->music.disc_starts++;
    OW_ASSERT_EQ_INT(ow_audio_disc_play(other, 26, 0u, 75u), 0);
    for (i = 0; i < 40; i++) {
        OW_ASSERT(the_disc_goes_on(sim, audio, bridge, other) < 1e-6f);
        if (i == 25) OW_ASSERT_EQ_INT(ow_audio_cd_command(audio, OW_CD_CMD_STATUS, 0), OW_CD_STATUS_PLAYING);
    }
    OW_ASSERT_EQ_INT(ow_audio_cd_command(audio, OW_CD_CMD_STATUS, 0), OW_CD_STATUS_STOPPED);

    /* rag02's calm piece is softer, and stops with the generator. */
    sim->mission.atmo_raw.cd_track = 0x0E;
    ow_music_begin(sim);
    sim->sounds.generator = 1;
    OW_ASSERT_EQ_INT(ow_audio_bridge_on_mission_load(bridge, sim, audio), 0);
    OW_ASSERT_EQ_INT(ow_audio_disc_play(other, 19, 0u, 0u), 0);
    ow_audio_disc_loud(other, (float)(115 * 115 * 0x7777 / 0x3F01) / 65535.0f);
    for (i = 0; i < 10; i++) OW_ASSERT(the_disc_goes_on(sim, audio, bridge, other) < 1e-6f);
    sim->sounds.generator = 0;
    (void)the_disc_goes_on(sim, audio, bridge, other);
    OW_ASSERT_EQ_INT(ow_audio_cd_command(audio, OW_CD_CMD_STATUS, 0), OW_CD_STATUS_STOPPED);
    OW_ASSERT_EQ_INT(ow_audio_file_is_playing(audio, OW_AUDIO_FILE_MUSIC), 1);
    /* And track 23 of rag06 has no end of its own. */
    sim->mission.atmo_raw.cd_track = 0x12;
    ow_music_begin(sim);
    OW_ASSERT_EQ_INT(ow_audio_bridge_on_mission_load(bridge, sim, audio), 0);
    OW_ASSERT_EQ_INT(ow_audio_file_is_playing(audio, OW_AUDIO_FILE_MUSIC), 0);
    ow_music_script(sim, 7);
    OW_ASSERT_EQ_INT(ow_audio_disc_play(other, 23, 0u, 0u), 0);
    ow_audio_disc_loud(other, 30583.0f / 65535.0f);
    for (i = 0; i < 40; i++) OW_ASSERT(the_disc_goes_on(sim, audio, bridge, other) < 1e-6f);
    /* It does not go on in a mission that has nothing from the disc yet. */
    sim->mission.atmo_raw.cd_track = 0x02;
    ow_music_begin(sim);
    OW_ASSERT_EQ_INT(ow_audio_bridge_on_mission_load(bridge, sim, audio), 0);
    (void)the_disc_goes_on(sim, audio, bridge, other);
    OW_ASSERT_EQ_INT(ow_audio_cd_command(audio, OW_CD_CMD_STATUS, 0), OW_CD_STATUS_STOPPED);

    /* Half as loud is half of it. It ends with its folder, and is there again with that. */
    ow_audio_set_vfs(audio, vfs);
    for (i = 0; i < 3; i++) {
        static float one[2 * FRAMES], two[2 * FRAMES];
        float most = 0.0f, off = 0.0f;
        int k;
        ow_audio_set_vfs(other, i == 1 ? NULL : vfs);
        OW_ASSERT_EQ_INT(ow_audio_disc_play(audio, 26, 750u, 0u), 0);
        OW_ASSERT_EQ_INT(ow_audio_disc_play(other, 26, 750u, 0u) == 0, i != 1);
        ow_audio_disc_loud(audio, 0.25f);
        ow_audio_disc_loud(other, 0.5f);
        ow_audio_mix_frames(audio, one, FRAMES);
        ow_audio_mix_frames(other, two, FRAMES);
        for (k = 0; k < 2 * FRAMES; k++) {
            most = fmaxf(most, fabsf(one[k]));
            off  = fmaxf(off, fabsf(two[k] - (i == 1 ? 0.0f : 2.0f * one[k])));
        }
        OW_ASSERT(most > 0.001f && off < 1e-6f);
    }

    ow_audio_bridge_shutdown(bridge);
    ow_audio_destroy(audio);
    ow_audio_destroy(other);
    stage_free(s);
}

static void test_the_mixer(const ow_vfs *vfs)
{
    static const int32_t here[3] = {0, 100, 100};
    ow_audio_config cfg;
    stage *s = stage_new();
    ow_sim *sim = s->sim;
    int i, one, two;
    stage_open(s, 0, 0, 100);
    snprintf(sim->mission.environment_stem, sizeof sim->mission.environment_stem, "oasis01");
    ow_audio_config_defaults(&cfg);
    cfg.vfs         = vfs;
    cfg.open_device = 0;
    OW_ASSERT_EQ_INT(ow_audio_create(&g_audio, &cfg), 0);
    OW_ASSERT_EQ_INT(ow_audio_bridge_init(&g_bridge), 0);
    OW_ASSERT_EQ_INT(ow_audio_bridge_on_mission_load(g_bridge, sim, g_audio), 0);
    asked(sim);

    /* The same sound of the same number is heard once, however often he asks. */
    for (i = 0; i < 3; i++) ow_sound(sim, 0x52, 1, OW_SOUND_AS_IT_IS, here);
    one = plays(sim, 0);
    OW_ASSERT(one > 0);
    ow_sound(sim, 0x52, 1, OW_SOUND_AS_IT_IS, here);
    ow_sound_along(sim, 0x52, 1, here);
    OW_ASSERT_EQ_INT(plays(sim, 0), one);
    ow_sound(sim, 0x52, 11, OW_SOUND_AS_IT_IS, here); /* another's */
    two = plays(sim, 0);
    OW_ASSERT_EQ_INT(two, 2 * one);
    ow_sound_end(sim, 0x52, 1);
    OW_ASSERT_EQ_INT(plays(sim, 0), one);
    ow_sound(sim, 0x52, 12, OW_SOUND_AS_IT_IS, here);
    ow_sound_end(sim, 0x52, OW_SOUND_NOBODY);
    OW_ASSERT_EQ_INT(plays(sim, 0), 0);

    /* Of the click there is one at a time, whoever asks, and another when it is over. */
    for (i = 0; i < 5; i++) ow_sound(sim, 0x7A, OW_SOUND_NOBODY, 0x3C, here);
    one = plays(sim, 0);
    OW_ASSERT(one > 0);
    for (i = 0; i < 200 && plays(sim, 1) > 0; i++) ow_sound(sim, 0x7A, OW_SOUND_NOBODY, 0x3C, here);
    OW_ASSERT_EQ_INT(i, 200);
    for (i = 0; i < 200 && plays(sim, 1) > 0; i++) {}
    OW_ASSERT(i < 200);

    /* This level has a bank of its own, and none of the others' sounds. */
    ow_sound(sim, 0x87, 0, OW_SOUND_AS_IT_IS, here);
    OW_ASSERT(plays(sim, 0) > 0);
    ow_sound_end(sim, 0x87, 0);
    ow_sound(sim, 0x91, 0, OW_SOUND_AS_IT_IS, here);
    OW_ASSERT_EQ_INT(plays(sim, 0), 0);

    /* One speaks after the other. */
    ow_sound_voice(sim, 16);
    ow_sound_voice(sim, 9);
    (void)plays(sim, 0);
    OW_ASSERT_EQ_INT(ow_audio_voice_is_done(g_audio), 0);
    for (one = two = i = 0; i < 2000; i++) {
        const int done = ow_audio_voice_is_done(g_audio);
        one += done;
        two += !done;
        (void)plays(sim, 1);
    }
    OW_ASSERT(two > 20 && one > 1000);
    OW_ASSERT_EQ_INT(ow_audio_voice_is_done(g_audio), 1);
    ow_sound_voice(sim, 9);
    ow_sound_voice(sim, 16);
    (void)plays(sim, 1);
    OW_ASSERT_EQ_INT(ow_audio_voice_is_done(g_audio), 0);
    ow_sound_hush(sim); /* and nobody at all */
    (void)plays(sim, 0);
    OW_ASSERT_EQ_INT(ow_audio_voice_is_done(g_audio), 1);
    (void)plays(sim, 1);
    OW_ASSERT_EQ_INT(ow_audio_voice_is_done(g_audio), 1);

    ow_sound(sim, 0x52, 1, OW_SOUND_AS_IT_IS, here);
    ow_sound_voice(sim, 16);
    ow_sound_voice(sim, 9);
    OW_ASSERT(plays(sim, 0) > 0);
    ow_audio_bridge_quiet(g_bridge, g_audio);
    OW_ASSERT_EQ_INT(plays(sim, 1), 0);
    OW_ASSERT_EQ_INT(ow_audio_voice_is_done(g_audio), 1);
    ow_sound(sim, 0x52, 1, OW_SOUND_AS_IT_IS, here); /* and it can begin again */
    OW_ASSERT(plays(sim, 0) > 0);

    ow_audio_bridge_shutdown(g_bridge);
    ow_audio_destroy(g_audio);
    stage_free(s);
}
#endif

/* ---- what the browser gets ------------------------------------------------- */

enum { BROWSER = 64 }; /* as many wait for it at most */

typedef struct web_sound {
    int    id, vol, pos[3];
    double dist, pan;
    char   kind[16], somewhere[8];
} web_sound;

/* Whatever fits into so many bytes */
static int browser_gets(ow_audio_bridge *bridge, ow_sim *sim, size_t size, web_sound got[BROWSER])
{
    static char json[16384];
    const char *at   = json;
    const int length = ow_audio_bridge_drain_web_events_json(bridge, sim, json, size);
    int n            = 0;
    if (length != (int)strlen(json) || strlen(json) >= size) return -1;
    while ((at = strstr(at + 1, "{\"kind\"")) != NULL && n < BROWSER) {
        web_sound *const g = &got[n];
        n += sscanf(at, "{\"kind\":\"%15[a-z]\",\"sfx_id\":%d,\"positional\":%7[a-z],\"pos\":[%d,%d,%d],"
                        "\"dist\":%lf,\"pan\":%lf,\"vol\":%d}", g->kind, &g->id, g->somewhere, &g->pos[0], &g->pos[1],
                    &g->pos[2], &g->dist, &g->pan, &g->vol) == 9;
    }
    return n;
}

static void test_what_the_browser_gets(void)
{
    static const struct {
        int32_t     id;
        const char *kind;
    } kinds[] = {{0, "hurt"},      {0x21, "hurt"},   {0x22, "weapon"}, {0x2D, "weapon"}, {0x2E, "hurt"},
                 {0x33, "hurt"},   {0x34, "weapon"}, {0x46, "weapon"}, {0x47, "ui"},     {0x48, "explosion"},
                 {0x52, "jetpack"}, {0x59, NULL},    {0x80, "glider"}, {0x9D, "weapon"}, {0xA3, NULL}};
    static const int32_t here[3] = {0, 100, 100};
    web_sound got[BROWSER];
    ow_audio_bridge *bridge = NULL;
    stage *s = stage_new();
    ow_sim *const sim = s->sim;
    int32_t at[3], axes[9], pos[3], bank, index, i, k;
    int n, all, before;
    stage_open(s, 0, 0, 100);
    OW_ASSERT_EQ_INT(ow_audio_bridge_init(&bridge), 0);
    OW_ASSERT_EQ_INT(ow_audio_bridge_on_mission_load(bridge, sim, NULL), 0);
    (void)asked(sim);
    for (i = 0; i < (int32_t)(sizeof kinds / sizeof kinds[0]); i++) { /* Is there a tone for it, and which? */
        ow_sound(sim, kinds[i].id, OW_SOUND_NOBODY, 55, NULL);
        OW_ASSERT_EQ_INT(ow_audio_bridge_sync(bridge, sim, NULL, 220u), 1);
        n = browser_gets(bridge, sim, 16384u, got);
        OW_ASSERT_EQ_INT(n, kinds[i].kind != NULL);
        if (n != 1) continue;
        OW_ASSERT_EQ_INT(got[0].id, kinds[i].id);
        OW_ASSERT_STREQ(got[0].kind, kinds[i].kind);
        OW_ASSERT_STREQ(got[0].somewhere, "false");
        OW_ASSERT_EQ_INT(got[0].vol, 55);
        OW_ASSERT(got[0].dist == 0.0 && got[0].pan == 0.0);
    }

    /* Beside him, ahead, half to the left, and where he is */
    ow_sim_camera(sim, at, axes);
    for (i = 0; i < 4; i++) {
        static const int32_t ways[4][2] = {{2048, 0}, {0, 2048}, {-1024, 1024}, {0, 0}};
        static const double  pans[4] = {1.0, 0.0, -0.71, 0.0}, away[4] = {2048.0, 2048.0, 1448.2, 0.0};
        for (k = 0; k < 3; k++) pos[k] = at[k] + (axes[k] * ways[i][0] + axes[3 + k] * ways[i][1]) / 4096;
        ow_sound(sim, 0x48, i, OW_SOUND_AS_IT_IS, pos);
        OW_ASSERT_EQ_INT(ow_audio_bridge_sync(bridge, sim, NULL, 220u), 1);
        OW_ASSERT_EQ_INT(browser_gets(bridge, sim, 16384u, got), 1);
        OW_ASSERT(fabs(got[0].dist - away[i]) < 1.1 && fabs(got[0].pan - pans[i]) < 0.011);
        OW_ASSERT_EQ_INT(memcmp(got[0].pos, pos, sizeof pos), 0);
        OW_ASSERT_STREQ(got[0].somewhere, "true");
        OW_ASSERT_EQ_INT(got[0].vol, 100);
    }

    /* As many of each as the table says, for as long as a tone lasts */
    for (i = 0; i < 0xA4; i++) {
        const ow_sound_info *const sound = ow_sound_look_up(i, &bank, &index);
        if (sound == NULL) continue;
        ow_audio_bridge_quiet(bridge, NULL);
        for (k = 0; k < 4 * sound->most; k++) ow_sound(sim, i, k / 2, OW_SOUND_AS_IT_IS, here); /* each of them twice */
        (void)ow_audio_bridge_sync(bridge, sim, NULL, 33u);
        n = browser_gets(bridge, sim, 16384u, got);
        OW_ASSERT(n == 0 || n == sound->most);
        ow_sound(sim, i, 50, OW_SOUND_AS_IT_IS, here);
        (void)ow_audio_bridge_sync(bridge, sim, NULL, 219u);
        OW_ASSERT_EQ_INT(browser_gets(bridge, sim, 16384u, got), 0);
        ow_sound(sim, i, 0, OW_SOUND_AS_IT_IS, here);
        (void)ow_audio_bridge_sync(bridge, sim, NULL, 1u);
        OW_ASSERT_EQ_INT(browser_gets(bridge, sim, 16384u, got), n > 0);
    }

    /* The last ones wait, and come one after another. */
    ow_audio_bridge_quiet(bridge, NULL);
    for (i = 0; i < BROWSER + 6; i++) ow_sound(sim, i, i, OW_SOUND_AS_IT_IS, (int32_t[3]){i, 0, 0});
    (void)ow_audio_bridge_sync(bridge, sim, NULL, 33u);
    n      = browser_gets(bridge, sim, 700u, got);
    all    = n;
    before = -1;
    OW_ASSERT(n > 2 && n < 9);
    for (; n > 0; n = browser_gets(bridge, sim, 700u, got), all += n)
        for (i = 0; i < n; i++) {
            OW_ASSERT(got[i].pos[0] > before);
            before = got[i].pos[0];
        }
    OW_ASSERT_EQ_INT(all, BROWSER);
    OW_ASSERT_EQ_INT(before, BROWSER + 5);
    ow_audio_bridge_shutdown(bridge);
    stage_free(s);
}

/* What happens while the sound is switched off is not heard later. */
static void test_switched_off(const char *game_dir)
{
    char json[8192];
    ow_game_config cfg;
    ow_game *game = NULL;
    ow_game_config_defaults(&cfg);
    cfg.game_dir      = game_dir;
    cfg.headless      = 1;
    cfg.offscreen     = 1;
    cfg.enable_audio  = 0;
    cfg.enable_input  = 0;
    cfg.renderer_name = "none";
    OW_ASSERT_EQ_INT(ow_game_create(&cfg, &game), 0);
    OW_ASSERT_EQ_INT(ow_game_load_mission(game, "mik01", NULL, 1u), 0);
    ow_game_step(game, 33u);
    OW_ASSERT(ow_game_sim(game)->sounds.begun[0x59][(37 - OW_SOUND_NOBODY) / 32] != 0u); /* a fire of the level */
    ow_sound(ow_game_sim(game), 0x4F, OW_SOUND_NOBODY, OW_SOUND_AS_IT_IS, NULL);
    (void)ow_audio_bridge_drain_web_events_json(ow_game_audio_bridge(game), ow_game_sim(game), json, sizeof json);
    OW_ASSERT(strstr(json, "\"explosion\",\"sfx_id\":79,") != NULL);
    OW_ASSERT(strstr(json, "\"sfx_id\":89") == NULL); /* the fires of the level, for which it has no tone */
    ow_sound(ow_game_sim(game), 0x4E, OW_SOUND_NOBODY, OW_SOUND_AS_IT_IS, NULL);
    ow_game_set_audio_muted(game, 1);
    ow_game_step(game, 33u);
    ow_game_set_audio_muted(game, 0);
    (void)ow_audio_bridge_drain_web_events_json(ow_game_audio_bridge(game), ow_game_sim(game), json, sizeof json);
    OW_ASSERT(strstr(json, "\"sfx_id\"") == NULL);
    ow_game_destroy(game);
}

int main(void)
{
    const char *game_dir = getenv("OW_TEST_GAME_DIR");
    OW_RUN_TEST(test_a_request);
    OW_RUN_TEST(test_what_is_left);
    OW_RUN_TEST(test_what_the_mixer_is_told);
    OW_RUN_TEST(test_numbers);
    OW_RUN_TEST(test_voices);
    OW_RUN_TEST(test_each_shot);
    OW_RUN_TEST(test_flames);
    OW_RUN_TEST(test_on_the_ground);
    OW_RUN_TEST(test_time_is_over);
    OW_RUN_TEST(test_fires);
    OW_RUN_TEST(test_a_touch);
    OW_RUN_TEST(test_his_jets_and_his_landing);
    OW_RUN_TEST(test_his_wings);
    OW_RUN_TEST(test_as_he_stands);
    OW_RUN_TEST(test_nothing_to_shoot_with);
    OW_RUN_TEST(test_with_him);
    OW_RUN_TEST(test_what_he_takes);
    OW_RUN_TEST(test_he_falls_crying);
    OW_RUN_TEST(test_he_falls_for_ever);
    OW_RUN_TEST(test_who_comes_by);
    OW_RUN_TEST(test_the_levels_own);
    OW_RUN_TEST(test_the_shaft);
    OW_RUN_TEST(test_the_generator);
    OW_RUN_TEST(test_the_structures);
    OW_RUN_TEST(test_what_the_script_sets_going);
    OW_RUN_TEST(test_the_lift_stops);
    OW_RUN_TEST(test_the_banks);
    OW_RUN_TEST(test_what_the_browser_gets);
#if defined(OW_STANDALONE_HAVE_AUDIO) && OW_STANDALONE_HAVE_AUDIO
    OW_RUN_TEST(test_what_the_mixer_gets);
    OW_RUN_TEST(test_near_and_right);
    OW_RUN_TEST(test_how_many_at_once);
    OW_RUN_TEST(test_who_speaks);
    OW_RUN_TEST(test_the_music);
    OW_RUN_TEST(test_another_folder);
#endif
    if (game_dir != NULL && game_dir[0] != '\0') {
        ow_vfs *vfs = NULL;
        if (ow_vfs_mount(&vfs, game_dir, NULL) != OW_VFS_OK) {
            fprintf(stderr, "FAIL the game's files cannot be read\n");
            return 1;
        }
        test_against_the_program(vfs);
        test_switched_off(game_dir);
#if defined(OW_STANDALONE_HAVE_AUDIO) && OW_STANDALONE_HAVE_AUDIO
        test_the_mixer(vfs);
        test_the_disc(vfs);
#endif
        ow_vfs_unmount(vfs);
    } else {
        printf("SKIP the program's tables and the mixer (OW_TEST_GAME_DIR unset)\n");
    }
    printf("sounds: %d checks, %d failed\n", ow_test_checks, ow_test_failures);
    return ow_test_failures != 0;
}
