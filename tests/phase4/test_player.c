/* test_player.c - the player's hands and his end: the keys for his weapons,
 * the trigger, wings on the ground, how he dies, what he says then, and how
 * long it takes. He stands on a small level of our own (small_level.h), so
 * this needs no game files. The numbers are those of the original's code; in
 * the game's own missions all of it is the same as there, update by update
 * (tests/phase4/test_recordings.c). */
#include "../phase3/ow_test.h"

#include "stage.h"

/* A soldier with six weapons: what is in each, and how many rounds */
static ow_sim_remote_player *arm(stage *s, const int32_t ids[6], const int32_t rounds[6])
{
    ow_sim_remote_player *rp = &s->sim->players[0];
    int i;
    for (i = 0; i < 6; i++) {
        const ow_weapon_spec *ws = ow_weapon_get(ids[i]);
        rp->combat.weapon_ids[i]      = ids[i];
        rp->combat.weapon_ammo[i]     = rounds[i];
        rp->combat.weapon_max_ammo[i] = ws != NULL ? ws->max_ammo : 0;
        rp->combat.weapon_cd_ticks[i] = 0;
    }
    rp->combat.active_weapon_slot = 0;
    s->sim->player.combat = rp->combat;
    return rp;
}

static void take(stage *s, int slot)
{
    s->sim->players[0].combat.active_weapon_slot = slot;
    s->sim->player.combat.active_weapon_slot = slot;
}

static int shots_of(const stage *s, int32_t weapon)
{
    int i, n = 0;
    for (i = 0; i < (int)OW_SIM_MAX_PROJECTILES; i++)
        n += s->sim->projectiles[i].active && s->sim->projectiles[i].weapon_id == weapon;
    return n;
}

/* 0x46E974 #2: they pass over what is spent, though never over the first, and
 * both must be up before they change it again. */
static void test_the_next_weapon_and_the_one_before(void)
{
    static const int32_t ids[6] = {0, 1, 1, 13, 6, -1}, rounds[6] = {0, 0, 5, 0, 2, 0};
    static const int next[5] = {2, 4, 0, 2, 4}, before[5] = {2, 0, 4, 2, 0};
    stage *s = stage_new();
    const ow_sim_remote_player *rp;
    int i;
    stage_open(s, 0, 0, 100);
    stage_run(s, 20, 0u);
    rp = arm(s, ids, rounds);
    for (i = 0; i < 5; i++) {
        stage_step(s, OW_SIM_ACT_WEAP_NEXT);
        OW_ASSERT_EQ_INT(rp->combat.active_weapon_slot, next[i]);
        OW_ASSERT_EQ_INT(s->sounds[0x5F], i + 1);
        stage_run(s, 3, OW_SIM_ACT_WEAP_NEXT);
        stage_step(s, OW_SIM_ACT_WEAP_PREV); /* the other one, before this was up */
        OW_ASSERT_EQ_INT(rp->combat.active_weapon_slot, next[i]);
        stage_step(s, 0u);
    }
    for (i = 0; i < 5; i++) {
        stage_step(s, OW_SIM_ACT_WEAP_PREV);
        OW_ASSERT_EQ_INT(rp->combat.active_weapon_slot, before[i]);
        stage_step(s, 0u);
    }
    /* with both at once the next one comes */
    stage_step(s, OW_SIM_ACT_WEAP_PREV | OW_SIM_ACT_WEAP_NEXT);
    OW_ASSERT_EQ_INT(rp->combat.active_weapon_slot, 2);
    stage_free(s);
}

/* 0x46E974 #8 */
static void test_the_trigger(void)
{
    static const int32_t ids[6] = {0, 1, 13, -1, 6, -1}, rounds[6] = {15, 30, 7, 0, 0, 0};
    stage *s = stage_new();
    ow_sim_remote_player *rp;
    int i;
    stage_open(s, 0, 0, 100);
    stage_run(s, 20, 0u);
    rp = arm(s, ids, rounds);
    /* the key of the second weapon fires that, and he keeps in his hand what he has */
    stage_step(s, OW_SIM_ACT_FIRE_SECONDARY);
    OW_ASSERT_EQ_INT(rp->combat.weapon_ammo[1], 29);
    OW_ASSERT_EQ_INT(rp->combat.weapon_ammo[0], 15);
    OW_ASSERT_EQ_INT(rp->combat.active_weapon_slot, 0);
    stage_step(s, 0u);
    /* five of the swarm leave for one pull, the last of them by themselves */
    take(s, 2);
    stage_step(s, OW_SIM_ACT_FIRE_PRIMARY);
    OW_ASSERT_EQ_INT(rp->combat.weapon_ammo[2], 6);
    OW_ASSERT_EQ_INT(shots_of(s, 13), 1);
    stage_step(s, 0u);
    OW_ASSERT_EQ_INT(rp->combat.weapon_ammo[2], 5); /* that made it five to go: the salvo is over */
    OW_ASSERT_EQ_INT(shots_of(s, 13), 2);
    stage_run(s, 3, 0u);
    OW_ASSERT_EQ_INT(rp->combat.weapon_ammo[2], 5);
    while (rp->combat.weapon_cd_ticks[2] > 0) stage_step(s, 0u);
    stage_step(s, OW_SIM_ACT_FIRE_PRIMARY);
    rp->hp = 1; /* a hit kills him now, and the rest of the five go on their way all the same */
    (void)ow_combat_apply_player_hit(s->sim, 0, 5, 5, -1, 0.0f, 0.0f, 0.0f);
    OW_ASSERT(rp->hp <= 0);
    stage_run(s, 6, 0u);
    OW_ASSERT_EQ_INT(rp->combat.weapon_ammo[2], 0);
    stage_run(s, 6, OW_SIM_ACT_FIRE_PRIMARY | OW_SIM_ACT_FIRE_SECONDARY); /* but nothing else does */
    OW_ASSERT_EQ_INT(rp->combat.weapon_ammo[1], 29);
    stage_free(s);

    s = stage_new();
    stage_open(s, 0, 0, 100);
    stage_run(s, 20, 0u);
    rp = arm(s, ids, rounds);
    take(s, 4); /* an empty one clicks as long as he pulls: 0x47011A asks for it each time */
    for (i = 0; i < 3; i++) {
        stage_run(s, 4, OW_SIM_ACT_FIRE_PRIMARY);
        stage_step(s, 0u);
        OW_ASSERT_EQ_INT(s->sounds[0x7A], 4 * (i + 1));
    }
    stage_free(s);
}

/* Nobody folds them on the ground but he himself. */
static void test_wings_on_the_ground(void)
{
    stage *s = stage_new();
    const ow_body_state *b = &s->sim->players[0].combat.body;
    int32_t y;
    int i;
    stage_open(s, 0, -3000, 100);
    s->sim->mission.mission_start = 2; /* he has some */
    stage_run(s, 20, 0u);
    OW_ASSERT_EQ_INT((int)b->glider_active, 0);
    stage_run(s, 5, OW_SIM_ACT_FORWARD);
    stage_step(s, OW_SIM_ACT_FORWARD | OW_SIM_ACT_GLIDER);
    OW_ASSERT_EQ_INT((int)b->glider_active, 1);
    y = s->sim->player.pos[1];
    for (i = 1; i < 12; i++) { /* they open in eight updates, */
        OW_ASSERT_EQ_INT((int)b->glider_anim_cnt, i < 8 ? i : 8);
        stage_step(s, OW_SIM_ACT_FORWARD);
    }
    stage_run(s, 19, OW_SIM_ACT_FORWARD);
    OW_ASSERT_EQ_INT((int)b->glider_active, 1);
    OW_ASSERT(s->sim->player.pos[1] > y);
    stage_step(s, OW_SIM_ACT_STRAFE_LEFT);
    OW_ASSERT_EQ_INT((int)b->roll_keys, 1);
    stage_step(s, OW_SIM_ACT_GLIDER | OW_SIM_ACT_STRAFE_LEFT);
    OW_ASSERT_EQ_INT((int)b->glider_active, 0);
    OW_ASSERT_EQ_INT((int)b->roll_keys, 0); /* on foot the same key is none to roll with */
    for (i = 7; i > -4; i--) { /* and fold in as many */
        OW_ASSERT_EQ_INT((int)b->glider_anim_cnt, i > 0 ? i : 0);
        stage_step(s, OW_SIM_ACT_STRAFE_LEFT);
    }
    stage_free(s);
    s = stage_new();
    b = &s->sim->players[0].combat.body;
    stage_open(s, 0, 0, 100); /* and without any the key does nothing */
    stage_run(s, 20, 0u);
    stage_step(s, OW_SIM_ACT_GLIDER);
    OW_ASSERT_EQ_INT((int)b->glider_active, 0);
    stage_free(s);
}

/* 0x471C5C: what is left goes below 0 and stays there, and nothing hurts the
 * dead. In water a hit costs two thirds, and its least is two thirds and one
 * more, though never more than the hit itself. */
static void test_hits(void)
{
    static const struct { int raw, least, armor, wet, costs, left; } hits[] = {
        {10, 2, 0, 0, 10, 0}, {10, 2, 6, 0, 4, 4}, {10, 5, 9, 0, 5, 7}, {4, 1, 40, 0, 1, 39},
        {10, 2, 0, 1, 6, 0},  {10, 9, 6, 1, 6, 5}, {1, 1, 0, 1, 0, 0},  {2, 2, 9, 1, 1, 9}
    };
    size_t i;
    for (i = 0u; i < sizeof hits / sizeof hits[0]; i++) {
        stage *s = stage_new();
        ow_sim_remote_player *rp = &s->sim->players[0];
        stage_open(s, 0, 0, 100);
        stage_run(s, 3, 0u);
        rp->hp = 50;
        rp->armor = hits[i].armor;
        rp->combat.body.in_water = (uint8_t)hits[i].wet;
        (void)ow_combat_apply_player_hit(s->sim, 0, hits[i].raw, hits[i].least, -1, 0.0f, 0.0f, 0.0f);
        OW_ASSERT_EQ_INT(50 - rp->hp, hits[i].costs);
        OW_ASSERT_EQ_INT(rp->armor, hits[i].left);
        rp->armor = 0;
        rp->combat.body.in_water = 0u;
        (void)ow_combat_apply_player_hit(s->sim, 0, 70, 1, -1, 0.0f, 0.0f, 0.0f);
        OW_ASSERT_EQ_INT(rp->hp, 50 - hits[i].costs - 70);
        OW_ASSERT_EQ_INT((int)rp->combat.body.death_posture, 16); /* a heavy hit */
        (void)ow_combat_apply_player_hit(s->sim, 0, 70, 1, -1, 0.0f, 0.0f, 0.0f);
        OW_ASSERT_EQ_INT(rp->hp, 50 - hits[i].costs - 70);
        stage_free(s);
    }
    for (i = 0u; i < 2u; i++) { /* a heavy one makes him cry out if he lives */
        stage *s = stage_new();
        ow_sim_remote_player *rp = &s->sim->players[0];
        stage_open(s, 0, 0, 100);
        stage_run(s, 3, 0u);
        rp->hp    = 25 + (int)i;
        rp->armor = 0;
        s->sim->audio_event_count = 0u;
        (void)ow_combat_apply_player_hit(s->sim, 0, 25, 1, -1, 0.0f, 0.0f, 0.0f);
        OW_ASSERT_EQ_INT(rp->hp, (int)i);
        OW_ASSERT_EQ_INT(rp->combat.body.vel[2], 0x230);
        OW_ASSERT_EQ_U32(s->sim->audio_event_count, 1u);
        OW_ASSERT_EQ_INT(s->sim->audio_events[0].sfx_id == 0x4E, i == 0u); /* or the bang with which he dies */
        stage_free(s);
    }
}

/* What the game's generator would say, one after the other */
typedef struct said {
    int32_t numbers[8];
    int     used;
} said;

static int32_t say(void *user)
{
    said *q = (said *)user;
    return q->numbers[q->used++ & 7];
}

/* 0x46E974 #10: half of them cry out at once, the others speak ten ticks later. */
static void test_the_last_words(void)
{
    static const struct { int32_t numbers[4]; int woman, high, posture, cry, voice, draws; } words[] = {
        {{1}, 0, 0, 15, 0x33, 0, 1},          {{1}, 1, 0, 15, 0x32, 0, 1},          {{1}, 0, 0x61, 15, 0x2F, 0, 1},
        {{1}, 1, 0x61, 15, 0x2E, 0, 1},       {{0, 2}, 0, 0, 15, 0, 0x1D, 2},       {{0, 3, 0}, 0, 0, 16, 0, 0x1D, 3},
        {{0, 3, 1}, 0, 0, 16, 0, 0x1C, 3},    {{0, 9, 3}, 0, 0, 17, 0, 0x1E, 3},    {{0, 1}, 0, 0, 18, 0, 0x1D, 2},
        {{0, 1}, 1, 0, 19, 0, 0x1D, 2},       {{0, 0}, 1, 0, 19, 0, 0x1C, 2},       {{0, 0}, 0, 0, 20, 0, 0x1B, 2}
    };
    size_t i;
    for (i = 0u; i < sizeof words / sizeof words[0]; i++) {
        ow_body_state b;
        said q;
        int cry = 0, voice = 0, ticks = 0, end = 0, heard_at = 0;
        memset(&b, 0, sizeof b);
        memset(&q, 0, sizeof q);
        memcpy(q.numbers, words[i].numbers, sizeof words[i].numbers);
        b.motion_female    = (uint8_t)words[i].woman;
        b.clearance        = words[i].high;
        b.death_posture    = (uint8_t)words[i].posture;
        b.death_timer_4610 = 500;
        while (end == 0 && ticks < 1000) {
            ow_body_last_words w;
            end = ow_body_death_timers_tick(&b, 2, 0, say, &q, &w, NULL, NULL);
            cry += w.cry;
            voice += w.voice;
            if (w.cry != 0 || w.voice != 0) heard_at = ticks;
            ticks += 2;
        }
        OW_ASSERT_EQ_INT(end, 1);
        OW_ASSERT_EQ_INT(ticks, 500);
        OW_ASSERT_EQ_INT(cry, words[i].cry);
        OW_ASSERT_EQ_INT(voice, words[i].voice);
        OW_ASSERT_EQ_INT(heard_at, words[i].cry != 0 ? 0 : 10);
        OW_ASSERT_EQ_INT(q.used, words[i].draws);
    }
}

/* Whoever falls out of the world cries or speaks at once, and three seconds
 * later it is over. Whoever has left the map has ten seconds to come back. */
static void test_a_fall_without_end(void)
{
    static const struct { int32_t numbers[3]; int woman, cry, voice; } words[] = {
        {{0}, 0, 0x2F, 0}, {{2}, 1, 0x2E, 0}, {{1, 16}, 0, 0, 0x1B}, {{1, 7}, 0, 0, 0x1C}, {{1, 8}, 1, 0, 0x1D}
    };
    ow_body_state b;
    size_t i;
    int ticks, end;
    for (i = 0u; i < sizeof words / sizeof words[0]; i++) {
        said q;
        int cry = 0, voice = 0;
        memset(&b, 0, sizeof b);
        memset(&q, 0, sizeof q);
        memcpy(q.numbers, words[i].numbers, sizeof words[i].numbers);
        b.motion_female = (uint8_t)words[i].woman;
        b.fall_death_timer_4612 = 1;
        for (ticks = 0, end = 0; end == 0 && ticks < 1000; ticks += 2) {
            ow_body_last_words w;
            end = ow_body_death_timers_tick(&b, 2, 0, say, &q, &w, NULL, NULL);
            cry += w.cry;
            voice += w.voice;
        }
        OW_ASSERT_EQ_INT(end, 1);
        OW_ASSERT_EQ_INT(ticks, 180);
        OW_ASSERT_EQ_INT(cry, words[i].cry);
        OW_ASSERT_EQ_INT(voice, words[i].voice);
        OW_ASSERT_EQ_INT((int)b.death_posture, 14);
    }
    memset(&b, 0, sizeof b);
    b.oob_timer_4614 = 1;
    for (ticks = 0, end = 0; end == 0 && ticks < 1000; ticks += 2)
        end = ow_body_death_timers_tick(&b, 2, 0, NULL, NULL, NULL, NULL, NULL);
    OW_ASSERT_EQ_INT(end, (int)OW_MISSION_FAILED);
    OW_ASSERT_EQ_INT(ticks, 600);
    OW_ASSERT_EQ_INT((int)b.dead, 0);
}

/* How he lies there: by a draw, but for a heavy hit, water, and in the air */
static void test_how_he_dies(void)
{
    int seen[32] = {0}, i, k;
    for (i = 0; i < 60; i++) {
        stage *s = stage_new();
        ow_sim_remote_player *rp = &s->sim->players[0];
        uint32_t before, after;
        int draws = 0;
        stage_open(s, 0, 0, i % 4 == 3 ? 3000 : 100);
        stage_run(s, i % 4 == 3 ? 3 : 20, 0u);
        OW_ASSERT_EQ_INT((int)rp->combat.body.airborne, i % 4 == 3);
        rp->hp = 1;
        rp->armor = 0;
        rp->combat.body.in_water = (uint8_t)(i % 4 == 2);
        s->sim->rng_state = before = 0x1234u + (uint32_t)i * 77777u;
        (void)ow_combat_apply_player_hit(s->sim, 0, i % 4 == 1 ? 26 : 5, 1, -1, 0.0f, 0.0f, 0.0f);
        after = s->sim->rng_state;
        for (k = 0; k < 64 && before != after; k++, draws++) before = before * 0x41C64E6Du + 0x3039u;
        OW_ASSERT(draws > 3 && draws < 24);
        k = rp->combat.body.death_posture;
        seen[k]++;
        if (i % 4 == 0) OW_ASSERT(k >= 15 && k <= 20);
        if (i % 4 == 1) OW_ASSERT_EQ_INT(k, 16);
        if (i % 4 == 2) OW_ASSERT_EQ_INT(k, 20);
        if (i % 4 == 3) OW_ASSERT_EQ_INT(k, 14);
        /* 0x416434: in the air he lies down when the ground is near */
        if (i % 4 == 3) {
            stage_run(s, 90, 0u);
            OW_ASSERT_EQ_INT((int)rp->combat.body.posture, 15);
        }
        stage_free(s);
    }
    for (k = 15; k <= 20; k++) OW_ASSERT(seen[k] > 0);
}

/* On his wings he tumbles on, or he stops, is gone until the next update, and
 * then flies on as if nothing had been (0x42F494, 0x434010, 0x42F568). When
 * one of the shots of an update has killed him he is not gone at all. */
static void test_he_dies_on_his_wings(void)
{
    int i, stops = 0;
    for (i = 0; i < 40; i++) {
        stage *s = stage_new();
        ow_sim_remote_player *rp = &s->sim->players[0];
        ow_body_state *b = &rp->combat.body;
        int32_t vy;
        int k;
        stage_open(s, 0, -3000, 3000);
        s->sim->mission.mission_start = 2;
        stage_run(s, 3, 0u);
        stage_run(s, 10, OW_SIM_ACT_GLIDER);
        OW_ASSERT_EQ_INT((int)b->glider_active, 1);
        s->sim->camera.view = OW_VIEW_FIRST;
        rp->hp = 1;
        rp->armor = 0;
        s->sim->rng_state = 0x1234u + (uint32_t)i * 77777u;
        (void)ow_combat_apply_player_hit(s->sim, 0, 5, 1, -1, 0.0f, 0.0f, 0.0f);
        OW_ASSERT_EQ_INT((int)b->dead, 1);
        if (b->hidden) {
            stops++;
            for (k = 0; k < 3; k++) OW_ASSERT_EQ_INT(b->vel[k], 0);
            /* that number was the last: there are no pieces of him */
            OW_ASSERT((s->sim->rng_state >> 16 & 0x7FFFu) < 10000u);
        } else {
            OW_ASSERT(b->vel[1] > 0);
            OW_ASSERT_EQ_INT(b->ang_vel[0], 0x2C0);
        }
        for (k = 0; k < 3; k++) {
            vy = b->vel[1];
            stage_step(s, 0u);
            OW_ASSERT_EQ_INT((int)b->hidden, 0);
            OW_ASSERT(b->vel[1] > vy);
            OW_ASSERT_EQ_INT(s->sim->camera.view, OW_VIEW_NEAR); /* nobody is to be seen from his own eyes then */
        }
        stage_free(s);
    }
    OW_ASSERT(stops > 5 && stops < 20); /* 10,000 of 32,768 */
}

/* 0x43883C: what a boss's bolt has got hold of comes back with it, by 12,800
 * units a second and by its own way as well, to where the bolt has left. There
 * he is hurt. */
static void test_a_bolt_pulls_him(void)
{
    static const int32_t left[3] = {0, 3000, 130};
    int female;
    for (female = 0; female < 2; female++) {
        stage *s = stage_new();
        ow_sim *sim = s->sim;
        ow_sim_remote_player *rp = &sim->players[0];
        const ow_sim_projectile *pr;
        int updates, i, k;
        stage_open(s, 0, 0, 100);
        rp->combat.gender = sim->player.combat.gender = female;
        stage_run(s, 20, 0u);
        rp->hp = 50;
        rp->armor = 0;
        pr = shoot(s, 34, left[0], left[1], left[2], 0, 2048);
        for (updates = 0; updates < 200 && s->sounds[0x4B] == 0; updates++) stage_step(s, 0u);
        OW_ASSERT(updates > 20 && updates < 200);
        OW_ASSERT_EQ_INT(s->sounds[0x32 + !female], 1);
        OW_ASSERT_EQ_INT(s->sounds[0x32 + female], 0);
        OW_ASSERT_EQ_INT(s->sounds[0x4F], 0); /* it does not go off */
        OW_ASSERT(pr->active && pr->back && pr->has && pr->ttl == 15);
        OW_ASSERT_EQ_INT(rp->hp, 48);
        OW_ASSERT(rp->pos[1] < 60);
        for (i = 0; i < 40 && pr->active; i++) {
            const int32_t was = rp->pos[1], step = (int32_t)(sim->clock.seconds * 12800.0f);
            stage_step(s, 0u);
            if (s->sounds[0xF] != 0) break;
            OW_ASSERT(rp->pos[1] > was + step / 2 && rp->pos[1] <= was + step + 200);
            OW_ASSERT_EQ_INT((int)rp->combat.body.pulled, 0); /* his figure has come after him */
            OW_ASSERT_EQ_INT(memcmp(rp->combat.body.figure, rp->pos, sizeof rp->pos), 0);
            OW_ASSERT_EQ_INT(rp->hp, 48); /* it does no more harm on the way */
        }
        OW_ASSERT(i > 4 && i < 12);
        OW_ASSERT_EQ_INT(s->sounds[0xF], 1);
        OW_ASSERT_EQ_INT(s->sounds[0x30 + !female], 1);
        OW_ASSERT_EQ_INT(rp->hp, 28);
        for (k = 0; k < 2; k++) OW_ASSERT(abs((int)(rp->pos[k] - left[k])) < 100);
        OW_ASSERT_EQ_INT(s->sounds[0x4B], 1);
        OW_ASSERT_EQ_INT(pr->ttl, 1);
        stage_free(s);
    }
}

/* It comes back from a wall, and when its time is up, with nobody. */
static void test_a_bolt_comes_back_alone(void)
{
    int up;
    for (up = 0; up < 2; up++) {
        stage *s = stage_new();
        const ow_sim_projectile *pr;
        int i, turns = 0;
        stage_open(s, 0, 0, 100);
        stage_run(s, 20, 0u);
        pr = shoot(s, 34, 1500, 0, 1500, up ? -1024 : 1024, 0);
        OW_ASSERT_EQ_INT(pr->back, 0);
        for (i = 0; i < 1200 && pr->active; i++) {
            if (up && pr->ttl > 6 && !pr->back) s->sim->projectiles[pr - s->sim->projectiles].ttl = 6;
            stage_step(s, 0u);
            turns += pr->back;
            if (turns == 1) OW_ASSERT_EQ_INT(pr->ttl, 15);
            if (turns == 1) OW_ASSERT_EQ_INT(pr->damage, up ? 2 : 0);
        }
        OW_ASSERT(turns > 0 && turns < 12 && i < 1200);
        OW_ASSERT_EQ_INT(pr->has, 0);
        OW_ASSERT(abs((int)pr->pos[0] - 1500) < 200 && abs((int)pr->pos[2] - 1500) < 300);
        OW_ASSERT_EQ_INT(s->sounds[0x4F] + s->sounds[0x4B] + s->sounds[0xF], 0);
        stage_free(s);
    }
}

int main(void)
{
    OW_RUN_TEST(test_the_next_weapon_and_the_one_before);
    OW_RUN_TEST(test_the_trigger);
    OW_RUN_TEST(test_wings_on_the_ground);
    OW_RUN_TEST(test_hits);
    OW_RUN_TEST(test_the_last_words);
    OW_RUN_TEST(test_a_fall_without_end);
    OW_RUN_TEST(test_how_he_dies);
    OW_RUN_TEST(test_he_dies_on_his_wings);
    OW_RUN_TEST(test_a_bolt_pulls_him);
    OW_RUN_TEST(test_a_bolt_comes_back_alone);
    OW_TEST_FINISH("player");
}
