/* OpenOutwars: the music of a mission and what is to be heard all around him
 * (0x4B0480 to 0x4B5F00). */
#include "standalone/ow_music.h"
#include "standalone/ow_proj_core.h"
#include "standalone/ow_sim.h"
#include "standalone/ow_sounds.h"

#include <stdio.h>
#include <string.h>

enum {
    ROWS = 28,
    MENUS = 0x1A, NETWORK = 0x1B, /* the rows that these take */
    FULL = 0x7F,
    SECOND = 75,                /* frames of the disc */
    LOOKS = 500000,             /* so often somebody looks whether the disc is over: microseconds */
    NONE = -2,                  /* nothing is about to change */
    /* the volumes as the game's installation sets them, for the recordings: 0 to 0xFFFF */
    VOLUME_DISC = 0x7777, VOLUME_SOUNDS = 0xFFFF
};

/* The table that 0x4B0480 fills. What comes from the disc begins with its track
 * and ends at that place, or with the track when there is none. Row 0x1A is the
 * menus', which choose for themselves. */
static const struct {
    uint8_t row, piece;
    int8_t  wait, loud;
    const char *file;
    uint8_t track, minutes, seconds, frames;
} PIECES[] = {
    {0x00, 2, 30, 118, NULL, 3, 3, 32, 15},
    {0x00, 3, 10, 127, "music/mm0_18l.wav", 0, 0, 0, 0},
    {0x01, 3, 30, 100, NULL, 4, 1, 59, 0},
    {0x02, 2, 7, 115, NULL, 5, 2, 1, 15},
    {0x02, 3, 10, 115, "music/om2_23l.wav", 0, 0, 0, 0},
    {0x03, 3, 30, 127, NULL, 6, 2, 1, 29},
    {0x04, 2, 7, 127, NULL, 7, 1, 59, 20},
    {0x04, 3, 7, 117, "music/om4_9l.wav", 0, 0, 0, 0},
    {0x05, 2, 30, 115, NULL, 8, 1, 59, 17},
    {0x05, 3, 2, 115, "music/om5_12l.wav", 0, 0, 0, 0},
    {0x06, 2, 0, 127, NULL, 10, 0, 0, 0},
    {0x06, 3, 30, 100, NULL, 9, 2, 1, 26},
    {0x07, 2, 20, 115, NULL, 11, 1, 56, 16},
    {0x07, 3, 10, 115, "music/om7_7bl.wav", 0, 0, 0, 0},
    {0x08, 2, 6, 127, NULL, 12, 1, 45, 20},
    {0x08, 6, 90, 120, "music/am1_1s.wav", 0, 0, 0, 0},
    {0x09, 2, 7, 127, NULL, 13, 2, 0, 20},
    {0x09, 3, 40, 127, "music/am2_2l.wav", 0, 0, 0, 0},
    {0x0A, 1, 20, 127, NULL, 14, 1, 57, 15},
    {0x0A, 3, 30, 127, "music/am3_4l.wav", 0, 0, 0, 0},
    {0x0B, 2, 30, 127, NULL, 15, 1, 56, 29},
    {0x0B, 3, 7, 127, "music/am4_1al.wav", 0, 0, 0, 0},
    {0x0C, 3, 3, 127, "music/am4_1al.wav", 0, 0, 0, 0},
    {0x0C, 5, 7, 127, NULL, 16, 1, 43, 29},
    {0x0D, 2, 30, 110, NULL, 18, 2, 1, 28},
    {0x0D, 6, 7, 115, "music/rm1_6s.wav", 0, 0, 0, 0},
    {0x0E, 2, -1, 120, "music/rm2_6h.wav", 0, 0, 0, 0},
    {0x0E, 3, 7, 115, NULL, 19, 2, 1, 14},
    {0x0F, 2, 50, 127, NULL, 20, 2, 4, 29},
    {0x0F, 3, 50, 127, "music/rm3_7al.wav", 0, 0, 0, 0},
    {0x10, 3, 40, 120, "music/rm4_8l.wav", 0, 0, 0, 0},
    {0x10, 6, 10, 105, NULL, 21, 2, 2, 13},
    {0x11, 1, 10, 127, NULL, 22, 1, 57, 29},
    {0x11, 2, 30, 127, "music/rm5_11w.wav", 0, 0, 0, 0},
    {0x12, 2, -1, 127, NULL, 23, 0, 0, 0},
    {0x13, 2, 10, 125, NULL, 24, 2, 1, 25},
    {0x13, 3, 20, 125, "music/jm1_15l.wav", 0, 0, 0, 0},
    {0x14, 1, 10, 127, NULL, 25, 1, 40, 13},
    {0x14, 3, 10, 127, "music/jm2_17w.wav", 0, 0, 0, 0},
    {0x15, 5, 7, 127, NULL, 26, 2, 11, 27},
    {0x16, 2, 10, 115, NULL, 27, 2, 2, 26},
    {0x16, 3, 7, 115, "music/sm1_19l.wav", 0, 0, 0, 0},
    {0x17, 2, 7, 127, NULL, 28, 1, 56, 22},
    {0x17, 3, 127, 120, "music/dm2_16l.wav", 0, 0, 0, 0},
    {0x18, 1, 10, 110, NULL, 29, 2, 0, 29},
    {0x18, 2, 7, 109, "music/dm3_21h.wav", 0, 0, 0, 0},
    {0x18, 3, 20, 127, "music/dm3_21l.wav", 0, 0, 0, 0},
    {0x19, 2, 60, 120, "music/dm4_22h.wav", 0, 0, 0, 0},
    {0x19, 3, 60, 115, "music/dm4_22l.wav", 0, 0, 0, 0},
    {0x19, 5, 7, 127, NULL, 30, 2, 0, 18},
    {0x1A, 1, 0, 110, "music/sfmshell.wav", 0, 0, 0, 0},
    {0x1A, 2, 0, 127, NULL, 2, 0, 47, 8},
    {0x1A, 3, 0, 115, "music/om4_9l.wav", 0, 0, 0, 0},
    {0x1A, 4, 0, 110, "music/spshell.wav", 0, 0, 0, 0},
    {0x1A, 5, 0, 115, "music/owcredit.wav", 0, 0, 0, 0},
    {0x1A, 6, 0, 110, "music/smshell.wav", 0, 0, 0, 0},
    {0x1B, 2, 90, 127, NULL, 0, 0, 0, 0},
};

static const struct {
    uint8_t row, which, loud;
    const char *file;
} AROUND[] = {
    {0x01, 3, 110, "music/junamb.wav"},
    {0x01, 2, 110, "music/h20amb.wav"},
    {0x05, 3, 115, "music/junamb.wav"},
    {0x05, 2, 127, "music/h20amb.wav"},
    {0x08, 5, 60, "music/wndamb.wav"},
    {0x09, 5, 60, "music/articamb.wav"},
    {0x0B, 3, 100, "music/tunelamb.wav"},
    {0x0B, 2, 100, "music/h20amb.wav"},
    {0x0C, 3, 100, "music/tunelamb.wav"},
    {0x0C, 2, 100, "music/h20amb.wav"},
    {0x0C, 5, 30, "music/articamb.wav"},
    {0x0D, 5, 55, "music/articamb.wav"},
    {0x0E, 3, 127, "music/tunelamb.wav"},
    {0x10, 0, 60, "music/ulysamb.wav"},
    {0x12, 1, 100, "music/cordamb.wav"},
    {0x13, 0, 50, "music/hydrnamb.wav"},
    {0x14, 0, 127, "music/queenamb.wav"},
    {0x16, 0, 40, "music/phnxamb.wav"},
    {0x17, 1, 100, "music/cordamb.wav"},
    {0x17, 2, 100, "music/h20amb.wav"},
    {0x19, 0, 50, "music/gausamb.wav"},
    {0x19, 4, 127, "music/queenamb.wav"},
    {0x1B, 2, 100, "music/h20amb.wav"},
};

/* Which of a row's pieces is on the disc, to begin with */
static const uint8_t ON_DISC[ROWS] = {2, 3, 2, 3, 2, 2, 3, 2, 2, 2, 1, 2, 5, 2, 3, 2, 6, 1, 2, 2, 1, 5, 2, 2, 1, 5, 2, 2};

static uint32_t place(int32_t track, int32_t minutes, int32_t seconds, int32_t frames)
{
    return (uint32_t)track | (uint32_t)minutes << 8 | (uint32_t)seconds << 16 | (uint32_t)frames << 24;
}

int32_t ow_music_disc_frames(uint32_t at)
{
    return ((int32_t)(at >> 8 & 0xFFu) * 60 + (int32_t)(at >> 16 & 0xFFu)) * SECOND + (int32_t)(at >> 24);
}

static void say(ow_music *m, char of, char does, uint32_t from, uint32_t to)
{
    if (m->says < OW_MUSIC_SAID) m->said[m->says++] = (ow_music_word){of, does, from, to};
}

/* ---- the disc ------------------------------------------------------------- */

static int64_t now_us(const ow_sim *sim)
{
    return (int64_t)sim->sim_time_us;
}

/* How long it plays from the beginning of what it has been told to play: 0 when nobody knows */
static int32_t disc_length(const ow_music *m)
{
    const uint32_t track = m->disc_from & 0xFFu;
    if ((m->disc_to & 0xFFu) == track) return ow_music_disc_frames(m->disc_to) - ow_music_disc_frames(m->disc_from);
    return track < OW_MUSIC_TRACKS ? m->lengths[track] : 0;
}

static int32_t disc_at(const ow_sim *sim)
{
    const ow_music *m    = &sim->music;
    const int32_t length = disc_length(m);
    const int64_t at     = (now_us(sim) - m->disc_us) * SECOND / 1000000;
    return length > 0 && at > length ? length : (int32_t)at;
}

static int disc_runs(const ow_sim *sim)
{
    const int32_t length = disc_length(&sim->music);
    return sim->music.disc_on && (length <= 0 || disc_at(sim) < length);
}

static void disc_loud(ow_music *m, int32_t loud)
{
    loud = loud * VOLUME_DISC / 0x3F01;
    if (m->disc_loud == loud) return;
    m->disc_loud = loud;
    say(m, 'c', '*', (uint32_t)loud, 0u);
}

/* 0x4F966C. Whoever looks whether it is over goes on doing so when he does already. */
static void disc_play(ow_sim *sim, uint32_t from, uint32_t to)
{
    ow_music *m  = &sim->music;
    m->disc_from = from;
    m->disc_to   = to;
    m->disc_us   = now_us(sim);
    m->disc_on   = 1u;
    m->disc_starts++;
    if (!m->looks) m->looked_us = -1;
    m->looks = 1u;
    say(m, 'c', '+', from, to);
}

/* 0x4F968C and 0x4F96A0: the player does the same for both */
static void disc_stop(ow_music *m)
{
    if (m->disc_on) say(m, 'c', '/', 0u, 0u);
    m->disc_on = m->looks = 0u;
}

/* 0x4B5CEE to 0x4B5EF8: when it has begun, and which seconds of the track it is about */
static void disc_marks(ow_sim *sim)
{
    ow_music *m = &sim->music;
    m->began_us = now_us(sim);
    m->from_s   = disc_at(sim) / SECOND;
    m->to_s     = ow_music_disc_frames(m->piece[m->on_disc].to) / SECOND;
}

/* 0x4B5C9C: the mission's piece from its beginning. That is also what happens
 * when it is over, but for two pieces that come only once. */
static void disc_piece(ow_sim *sim)
{
    ow_music *m             = &sim->music;
    const ow_music_piece *p = &m->piece[m->on_disc];
    if (m->plays > 0 && (m->id == 0x12 || (m->id == 6 && m->now == OW_MUSIC_FIGHT))) return;
    disc_loud(m, m->on_disc == m->now ? p->loud * p->fade : 0);
    disc_play(sim, p->from, p->to);
    disc_marks(sim);
    m->plays++;
}

/* 0x4F8A98 */
static void disc_look(ow_sim *sim)
{
    ow_music *m = &sim->music;
    if (!m->looks) return;
    if (m->looked_us < 0) m->looked_us = now_us(sim);
    if (now_us(sim) - m->looked_us < LOOKS) return;
    m->looked_us = now_us(sim);
    if (!disc_runs(sim)) disc_piece(sim);
}

/* ---- the files ------------------------------------------------------------ */

static void file_loud(ow_music *m, const ow_music_piece *p)
{
    const int32_t loud = p->loud * p->fade * OW_MUSIC_VOLUME / 0x7EFF81;
    if (m->file_loud == loud) return;
    m->file_loud = loud;
    say(m, 'w', '*', (uint32_t)loud, 0u);
}

static void file_play(ow_music *m, int32_t piece)
{
    m->file_now = piece;
    m->file_starts++;
    say(m, 'w', '+', (uint32_t)piece, 0u);
    file_loud(m, &m->piece[piece]);
}

static void file_stop(ow_music *m)
{
    if (m->file_now < 0) return;
    m->file_now = -1;
    say(m, 'w', '/', 0u, 0u);
}

static void around_loud(ow_music *m, int32_t which)
{
    const int32_t loud = which >= 0 ? m->around[which].loud * m->around[which].fade * VOLUME_SOUNDS / 0x7EFF81 : 0;
    if (m->around_loud == loud) return;
    m->around_loud = loud;
    say(m, 'a', '*', (uint32_t)loud, 0u);
}

/* ---- the ambience --------------------------------------------------------- */

/* The one of number which is as loud as fade says. */
static void around_fades(ow_music *m, int32_t which, int32_t fade)
{
    m->around[which].fade = (int8_t)fade;
    if (m->around_now == which) around_loud(m, which);
}

/* 0x4B3BA0: it dies away for 1,000 ticks and comes back in as many. */
static void around_swells(ow_music *m, int32_t which)
{
    const int32_t t = m->swell;
    around_fades(m, which, (t <= 1000 ? 1000 - t : t - 1000) * FULL / 1000);
    if (t >= 2000) m->swell = 0;
}

static void music_around(ow_sim *sim)
{
    static const int32_t WIND[3] = {0x1CE6, 0x47BB, 0x32FB}; /* 0x52BBF0 */
    ow_music *m         = &sim->music;
    const int32_t *ear  = sim->ear, *he = ow_sound_his_place(sim);
    const int under     = sim->player.combat.body.in_water != 0u;
    uint8_t wanted[OW_MUSIC_AROUND] = {0u}; /* 0xF8C2D1 on */
    static const uint8_t ORDER[OW_MUSIC_AROUND] = {4u, 0u, 1u, 3u, 5u, 2u};
    int32_t i;
    wanted[4] = sim->sounds.sting != 0;
    wanted[2] = under != 0;
    switch (m->id) {
    case 0x12: case 0x17:
        wanted[1] = m->now == OW_MUSIC_SILENCE;
        break;
    case 0x10: case 0x13: case 0x14: case 0x16:
        around_swells(m, 0);
        wanted[0] = m->id != 0x10 || !m->script[2];
        break;
    case 0x19: /* whichever it is, and not to the end */
        i = m->swell / 10;
        if (m->around_now >= 0) m->around[m->around_now].fade = (int8_t)(m->swell <= 1000 ? FULL - i : i - 73);
        around_loud(m, m->around_now);
        if (m->swell >= 2000) m->swell = 0;
        wanted[0] = 1u;
        break;
    case 9:
        wanted[5] = m->machines >= 2;
        break;
    case 0xD:
        around_swells(m, 5);
        wanted[5] = 1u;
        break;
    case 8: /* the wind, but not where the way goes in */
        around_swells(m, 5);
        i = ow_proj_dist_approx(WIND, ear);
        if (i >= 4200) {
            wanted[5] = 1u;
            around_fades(m, 5, i > 5300 ? FULL : (i - 4200) * FULL / 1800);
        }
        break;
    case 1: case 5: /* in the jungle, and not on its edges or above it */
        m->around[3].fade = FULL;
        if (ear[1] >= 0x9470 && ear[1] <= 0xE740 && ear[2] <= 0x4128) {
            i = ear[2] >= 0x2A80 ? (0x4128 - ear[2]) * FULL / 0x16A8 : FULL;
            if (ear[1] <= 0x9F2E)
                i = i * (ear[1] - 0x9470) / 0xABE;
            else if (ear[1] >= 0xDEA8)
                i = i * (0xE740 - ear[1]) / 0x898;
            around_fades(m, 3, i);
            wanted[3] = !under;
        }
        break;
    case 0xC: /* down there, and above it */
        if (he[2] >= -19000) {
            around_fades(m, 3, he[2] <= -18000 ? (he[2] + 19000) * FULL / 1000 : FULL);
            wanted[3] = !under;
        } else {
            around_fades(m, 5, he[2] >= -20000 ? (-19000 - he[2]) * FULL / 1000 : FULL);
            wanted[5] = 1u;
        }
        break;
    case 0xB:
        if (he[2] <= -42000) {
            around_fades(m, 3, he[2] >= -52000 ? (-42000 - he[2]) * FULL / 10000 : FULL);
            wanted[3] = !under;
        }
        break;
    case 0xE: /* the music dies away down there */
        if (he[0] <= -24000 && he[2] <= 0x9150) {
            if (he[2] >= 0x8CA0) {
                m->piece[OW_MUSIC_CALM].fade = (int8_t)(FULL - (0x9150 - he[2]) * FULL / 0x4B0);
                m->fades = 1u;
            }
            wanted[3] = 1u;
        }
        break;
    default:
        break;
    }

    for (i = 0; i < OW_MUSIC_AROUND; i++)
        if (wanted[ORDER[i]] && m->around[ORDER[i]].there && (m->missions || ORDER[i] == 2u)) break;
    if (i == OW_MUSIC_AROUND) {
        if (m->around_now >= 0) say(m, 'a', '/', 0u, 0u);
        m->around_now = -1;
    } else if (m->around_now != ORDER[i]) {
        if (m->around_now >= 0) say(m, 'a', '/', 0u, 0u);
        m->around_now = ORDER[i];
        m->around_starts++;
        say(m, 'a', '+', (uint32_t)m->around_now, 0u);
        around_loud(m, m->around_now);
    }
}

/* ---- the music ------------------------------------------------------------ */

/* 0x4B50FB and 0x4B4B7C: this is heard when a piece is about to end, as loud as the disc
 * when that ends by itself, and else as the music from files */
static void music_changes(ow_sim *sim, int32_t volume)
{
    static const uint8_t SOUNDS[3] = {0x5Du, 0x71u, 0x72u};
    int i;
    volume = volume * (sim->music.id == 0x13 || sim->music.id == 0x14 ? 100 : FULL) / FULL; /* 0x52BC1C */
    for (i = 0; i < 3; i++) ow_sound_of_music(sim, SOUNDS[i], volume);
}

/* 0x4B380C */
static void music_switch(ow_sim *sim, int32_t piece)
{
    ow_music *m             = &sim->music;
    const ow_music_piece *p = &m->piece[piece];
    const int32_t before    = m->now;
    const int was_file      = before > 0 && m->piece[before].file != NULL, ran = disc_runs(sim);
    int32_t loud            = m->piece[m->on_disc].loud;
    m->now                  = piece;
    if (m->stops && ran) disc_stop(m);
    if (piece == OW_MUSIC_SILENCE || p->file != NULL) { /* the disc goes on without being heard */
        loud = 0;
        file_stop(m);
        if (piece != OW_MUSIC_SILENCE) file_play(m, piece);
        if (piece != OW_MUSIC_SILENCE && m->id == MENUS) disc_stop(m); /* but not in a menu */
        m->began_us = 0;
    } else {
        file_stop(m);
        if (was_file ? m->back != 0u : before >= 0 || !ran) {
            disc_stop(m);
            m->wait = NONE;
            disc_piece(sim);
        }
        if (was_file && (!ran || m->id == MENUS)) disc_piece(sim);
        m->began_us = now_us(sim);
    }
    disc_loud(m, loud * p->fade);
    /* 0x4B3AAA resets the panel repaint count to four. The picture
     * for this tick was already drawn before the music changed. */
    sim->picture.panel.redraw_left = 4;
    m->told = 0u;
}

/* 0x4B4A24: that piece should play. Most of them let some frames pass before
 * they begin, and in the last six it can be heard that they will. */
static void music_wants(ow_sim *sim, int32_t piece)
{
    ow_music *m          = &sim->music;
    const int32_t before = m->now, most = m->piece[piece].wait;
    int32_t wait         = m->wait;
    if (before == OW_MUSIC_NOT_YET) {
        music_switch(sim, piece);
        wait = NONE;
    } else if (piece == before) {
        wait    = NONE;
        m->told = 0u;
    } else {
        if (wait == NONE) wait = most;
        if (wait == -1 || m->id == MENUS) {
            if (m->id == 8 && piece == OW_MUSIC_TENSE) sim->sounds.ticks = 0;
            music_switch(sim, piece);
            wait = NONE;
        } else {
            wait = wait > most ? most : wait - 1;
            if (wait <= 6 && !m->told && m->id != 0x0E && !(m->id == 0x0B && ow_sound_his_place(sim)[2] < -43000) &&
                !(m->id == 0x0C && !sim->sounds.sting)) {
                music_changes(sim, OW_MUSIC_VOLUME);
                m->told = 1u;
            }
        }
    }
    m->wait = wait;
    if (m->fades && m->now != m->on_disc) file_loud(m, &m->piece[m->now]);
    if (m->fades && m->now == m->on_disc) disc_loud(m, m->piece[m->now].loud * m->piece[m->now].fade);
    if (m->now == m->on_disc && m->now != before) disc_marks(sim);
}

/* 0x4B4DFC: is it a fight? It has other answers for rows with another piece on the
 * disc than the fight's, but none of those asks. */
static int music_is_fight(const ow_music *m)
{
    const int32_t near_by = m->enemies[0], see = m->enemies[3];
    return see > 1 || near_by > 1 || (m->now == OW_MUSIC_FIGHT && (near_by > 0 || see > 0));
}

/* Two missions have another piece on the disc for their end. */
static void music_on_disc(ow_music *m, int32_t piece, int8_t wait, int8_t loud, uint32_t from, uint32_t to)
{
    m->piece[piece] = (ow_music_piece){1u, wait, loud, loud, NULL, from, to};
    m->on_disc      = piece;
}

/* 0x4B51CE to 0x4B5930: the piece that there should be */
static int32_t music_piece(ow_sim *sim)
{
    ow_music *m           = &sim->music;
    const int32_t *he     = ow_sound_his_place(sim), now = m->now;
    const int32_t near_by = m->enemies[0], nearer = m->enemies[1], close = m->enemies[2], see = m->enemies[3];
    const int first       = now == OW_MUSIC_NOT_YET, fight = now == OW_MUSIC_FIGHT, wings = sim->sounds.wings != 0;
    if (!m->missions) return OW_MUSIC_FIGHT;
    switch (m->id) {
    case MENUS: return m->wish;
    case 0x00: return first || near_by > 3 || nearer > 2 || (fight && near_by > 0) ? OW_MUSIC_FIGHT : OW_MUSIC_CALM;
    case 0x01: return OW_MUSIC_CALM;
    case 0x02: case 0x03: case 0x04: return m->script[4] ? OW_MUSIC_FIGHT : OW_MUSIC_CALM;
    case 0x05: return m->since >= 500 && (music_is_fight(m) || (fight && near_by > 0)) ? OW_MUSIC_FIGHT : OW_MUSIC_CALM;
    case 0x06:
        if (!m->script[6]) return OW_MUSIC_CALM;
        if (m->asked >= 0) {
            m->plays = 0;
            music_on_disc(m, OW_MUSIC_FIGHT, 0, FULL, place(10, 0, 0, 0), place(11, 0, 0, 0));
        }
        return OW_MUSIC_FIGHT;
    case 0x07:
        return !first && ((fight && (close > 0 || see > 0)) || (nearer > 2 && see > 0)) ? OW_MUSIC_FIGHT : OW_MUSIC_CALM;
    case 0x08:
        return !first && ((see > 0 && near_by > 1) || see > 1 || (fight && nearer > 0)) ? OW_MUSIC_FIGHT : OW_MUSIC_TENSE;
    case 0x09: /* the calm one is not heard before the script says so */
        if (m->machines <= 1) return OW_MUSIC_FIGHT;
        if (!m->script[3]) m->piece[OW_MUSIC_CALM].fade = 0;
        return OW_MUSIC_CALM;
    case 0x0A: case 0x14: return wings ? OW_MUSIC_WINGS : OW_MUSIC_CALM;
    case 0x0B:
        if (first) return OW_MUSIC_CALM;
        if (he[2] >= -43000) return music_is_fight(m) || (fight && near_by > 0) ? OW_MUSIC_FIGHT : OW_MUSIC_CALM;
        m->stops = 1u;
        return see > 1 || near_by > 1 ? OW_MUSIC_CALM : OW_MUSIC_SILENCE;
    case 0x0C:
        if (he[2] > -19000 && close > 0) return OW_MUSIC_CALM;
        return sim->sounds.sting ? OW_MUSIC_LAST : OW_MUSIC_SILENCE;
    case 0x0D: return !first && (nearer >= 3 || (fight && nearer >= 1)) ? OW_MUSIC_FIGHT : OW_MUSIC_TENSE;
    case 0x0E:
        if (sim->sounds.generator) return he[0] <= -24000 && he[2] <= 0x8CA0 ? OW_MUSIC_SILENCE : OW_MUSIC_CALM;
        m->stops = 1u;
        return OW_MUSIC_FIGHT;
    case 0x0F:
        return first || (near_by >= 8 && see >= 7) || (near_by >= 5 && nearer >= 2) || nearer >= 3 ||
               (fight && nearer > 0 && close > 0) ? OW_MUSIC_FIGHT : OW_MUSIC_CALM;
    case 0x10:
        if (m->since_then) {
            m->stops = 1u;
            return OW_MUSIC_CALM;
        }
        if (first || (m->since >= 3000 && now == OW_MUSIC_CALM)) return OW_MUSIC_TENSE;
        if ((nearer >= 2 && see >= 1) || (now == OW_MUSIC_CALM && nearer > 0) || (m->big && see >= 1)) {
            m->since_then = m->big && see >= 1;
            m->since      = 0;
            return OW_MUSIC_CALM;
        }
        return OW_MUSIC_TENSE;
    case 0x11: return wings || m->flyer ? OW_MUSIC_WINGS : OW_MUSIC_FIGHT;
    case 0x12: return m->script[7] ? OW_MUSIC_FIGHT : OW_MUSIC_SILENCE;
    case 0x13: return m->assassins || m->big || m->script[1] ? OW_MUSIC_FIGHT : OW_MUSIC_CALM;
    case 0x15: return OW_MUSIC_LAST;
    case 0x16: return !first && ((nearer >= 2 && see > 0) || (fight && near_by > 1)) ? OW_MUSIC_FIGHT : OW_MUSIC_CALM;
    case 0x17: /* nothing before the first fight */
        if (first) return OW_MUSIC_SILENCE;
        if (near_by > 0 && see > 0) {
            m->since_then = 1u;
            return OW_MUSIC_FIGHT;
        }
        return m->since_then ? OW_MUSIC_CALM : OW_MUSIC_SILENCE;
    case 0x18: return wings ? OW_MUSIC_WINGS : near_by >= 3 || (fight && near_by > 0) ? OW_MUSIC_FIGHT : OW_MUSIC_CALM;
    case 0x19:
        if (!sim->sounds.sting) return near_by > 3 || nearer > 2 ? OW_MUSIC_FIGHT : OW_MUSIC_CALM;
        if (!m->since_then) {
            m->since_then = 1u;
            music_on_disc(m, OW_MUSIC_LAST, 7, 100u, place(14, 0, 0, 0), place(14, 2, 3, 0));
        }
        if (now == OW_MUSIC_LAST)
            m->back = 0u;
        else if (now > 0 && m->piece[now].file != NULL)
            m->back = 1u;
        return OW_MUSIC_LAST;
    default: return OW_MUSIC_FIGHT;
    }
}

/* 0x4B5008 */
static void music_goes_on(ow_sim *sim)
{
    ow_music *m = &sim->music;
    /* It has begun later in its frame than this comes in one, so a whole second is not over yet. */
    const int64_t goes_on = now_us(sim) - m->began_us - 1;
    if (m->now == m->on_disc && m->id != MENUS && (uint32_t)(goes_on / 1000000 + m->from_s) >= (uint32_t)(m->to_s - 1))
        music_changes(sim, VOLUME_DISC);
    m->wants = OW_MUSIC_NOT_YET;
    if (m->health <= 0 && m->id < MENUS) return;
    if (m->id == 8 && m->now == OW_MUSIC_TENSE) { /* it swells and falls */
        const int32_t t = sim->sounds.ticks, by = t * 89 / 4000;
        m->piece[OW_MUSIC_TENSE].fade = (int8_t)(t <= 4000 ? FULL - by : by - 51);
        m->fades = 1u;
        if (t >= 8000) sim->sounds.ticks = 0;
    }
    m->wants = music_piece(sim);
    music_wants(sim, m->wants);
    memset(m->enemies, 0, sizeof m->enemies);
    m->health = 100;
}

/* ---- from outside --------------------------------------------------------- */

/* 0x4B34E4: that row's music. In a network game it is that track of the disc, from its beginning to its end (0x4B2F6C). */
static void music_row(ow_sim *sim, int32_t id, int missions, int32_t track)
{
    /* 0x4B361E: the disc is heard at once; 0x4B378D: it does not begin yet. In the others it runs, but nobody hears it. */
    static const uint32_t HEARD = 1u << 0x00 | 1u << 0x01 | 1u << 0x03 | 1u << 0x06 | 1u << 0x0A | 1u << 0x0E | 1u << 0x0F |
                                  1u << 0x10 | 1u << 0x14 | 1u << 0x15 | 1u << 0x1B;
    static const uint32_t LATER = 1u << 0x02 | 1u << 0x09 | 1u << 0x0C | 1u << 0x12 | 1u << 0x13 | 1u << 0x17 | 1u << 0x19 |
                                  1u << MENUS;
    ow_music *m        = &sim->music;
    const ow_music was = *m;
    size_t i;
    memset(m, 0, sizeof *m);
    memcpy(m->lengths, was.lengths, sizeof m->lengths);
    m->disc_starts   = was.disc_starts;
    m->file_starts   = was.file_starts;
    m->around_starts = was.around_starts;
    m->now = m->around_now = m->file_now = m->asked = m->file_loud = m->disc_loud = m->around_loud = -1;
    m->wait     = NONE;
    m->health   = 100;
    m->fresh    = 1u;
    m->missions = (uint8_t)missions;
    m->id       = id;
    m->on_disc  = ON_DISC[id];
    for (i = 0u; i < sizeof PIECES / sizeof PIECES[0]; i++) {
        const int32_t begins = id == NETWORK ? track : PIECES[i].track;
        const int whole      = PIECES[i].minutes == 0u && PIECES[i].seconds == 0u;
        if (PIECES[i].row != id) continue;
        m->piece[PIECES[i].piece] = (ow_music_piece){
            1u, PIECES[i].wait, PIECES[i].loud, PIECES[i].loud, PIECES[i].file, place(begins, 0, 0, 0),
            whole ? place(begins + 1, 0, 0, 0) : place(begins, PIECES[i].minutes, PIECES[i].seconds, PIECES[i].frames)};
    }
    for (i = 0u; i < sizeof AROUND / sizeof AROUND[0]; i++)
        if (AROUND[i].row == id)
            m->around[AROUND[i].which] = (ow_music_piece){1u, 0, AROUND[i].loud, AROUND[i].loud, AROUND[i].file, 0u, 0u};

    /* 0x4B35FC */
    disc_loud(m, HEARD >> id & 1u ? m->piece[m->on_disc].loud * m->piece[m->on_disc].fade : 0);
    if (!(LATER >> id & 1u)) disc_play(sim, m->piece[m->on_disc].from, m->piece[m->on_disc].to);
}

void ow_music_begin(ow_sim *sim)
{
    const int32_t number = sim->mission.atmo_raw.cd_track;
    const int missions   = sim->mission.atmo_raw.sound_use_special_id != 0;
    music_row(sim, missions && number >= 0 && number < ROWS ? number : NETWORK, missions,
              number >= 2 && number < OW_MUSIC_TRACKS ? number : 2);
}

void ow_music_menu(ow_sim *sim, int32_t piece)
{
    if (sim->music.id != MENUS) music_row(sim, MENUS, 1, 0);
    sim->music.wish = piece;
    ow_music_frame(sim);
}

int32_t ow_music_whole_track(const ow_sim *sim)
{
    const ow_music_piece *p = &sim->music.piece[sim->music.on_disc];
    if (sim->music.id == 6) return 10;
    return (p->from & 0xFFu) != (p->to & 0xFFu) ? (int32_t)(p->from & 0xFFu) : 0;
}

/* The rate is in the first packet, and the last page says how many samples came before its end. */
int32_t ow_music_length(const uint8_t *ogg, size_t size)
{
    uint64_t samples = 0u;
    uint32_t rate    = 0u;
    size_t i;
    int k;
    for (i = 0u; i + 16u <= size && i < 256u && rate == 0u; i++)
        if (memcmp(ogg + i, "\001vorbis", 7) == 0)
            for (k = 3; k >= 0; k--) rate = rate << 8 | ogg[i + 12u + (size_t)k];
    if (rate == 0u || size < 27u) return 0;
    for (i = size - 27u; i > 0u && memcmp(ogg + i, "OggS", 4) != 0; i--) {}
    for (k = 7; k >= 0; k--) samples = samples << 8 | ogg[i + 6u + (size_t)k];
    samples = samples > UINT64_MAX / SECOND ? 0u : samples * SECOND / rate;
    return samples > INT32_MAX ? 0 : (int32_t)samples;
}

void ow_music_track(ow_sim *sim, int32_t track, int32_t frames)
{
    if (track > 0 && track < OW_MUSIC_TRACKS) sim->music.lengths[track] = frames;
}

void ow_music_update(ow_sim *sim)
{
    const int32_t most = sim->player.max_hp;
    sim->music.health  = most > 0 ? sim->player.hp * 100 / most : 100;
}

/* The classes count as their squads' codes say: 3, 7 and 11 are the assassins, 5 the
 * one that flies, 9 the hopper, 12 and 13 the berserkers, 28 the royal guard, 1 the
 * laborers, whom Rag04's music does not care for, and 8 the spawns. */
void ow_music_enemy(ow_sim *sim, int32_t kind, int32_t away, int32_t range, int sees)
{
    ow_music *m       = &sim->music;
    const int big     = kind == 0xC || kind == 0xD || kind == 4 || kind == 0x1C;
    const int no      = kind == 1 && m->id == 0x10;
    const int32_t two = kind == 3 || kind == 9 ? 2 : 1;
    if (away >= (kind == 0xD ? range * 3 / 2 : range)) return;
    if (big) m->big = 1u;
    m->enemies[0] += no ? 0 : big ? 3 : kind == 7 ? 2 : two;
    m->enemies[3] += sees && !no;
    if (away >= (kind == 0xD ? range : range / 2)) return;
    if (kind == 3 || kind == 0xB || kind == 7) m->assassins = 1u;
    if (kind == 5) m->flyer = 1u;
    m->enemies[1] += no ? 0 : big ? 3 : kind == 7 ? 2 : two;
    if (away >= (kind == 0xD ? range / 2 : range / 3)) return;
    m->enemies[2] += no || kind == 8 ? 0 : big ? 3 : two;
}

void ow_music_script(ow_sim *sim, int mode)
{
    ow_music *m = &sim->music;
    if (mode < 1 || mode > 7) return;
    m->script[mode] = 1u;
    m->asked        = mode;
    if (mode == 3) {
        m->piece[OW_MUSIC_CALM].fade = FULL;
        m->fades = 1u;
    }
}

void ow_music_frame(ow_sim *sim)
{
    ow_music *m = &sim->music;
    if (!m->fresh) m->says = 0u;
    m->fresh = 0u;
    disc_look(sim);
    music_around(sim);
    music_goes_on(sim);
    m->since += sim->clock.dt_ticks;
    m->swell += sim->clock.dt_ticks;
    m->big = m->assassins = m->flyer = m->fades = m->stops = 0u;
    m->machines = 0;
    m->asked    = -1;
}

size_t ow_music_text(const ow_sim *sim, char *out, size_t cap)
{
    const ow_music *m = &sim->music;
    size_t n = 0u;
    uint32_t i;
    for (i = 0u; i < m->says; i++) {
        const ow_music_word *w = &m->said[i];
        const char *between    = i > 0u ? ";" : "";
        int did;
        if (w->does == '/')
            did = snprintf(out + n, cap - n, "%s%c/", between, w->of);
        else if (w->does == '*')
            did = snprintf(out + n, cap - n, "%s%c*%d", between, w->of, (int)(int32_t)w->from);
        else if (w->of == 'c')
            did = snprintf(out + n, cap - n, "%sc%x-%x", between, (unsigned)w->from, (unsigned)w->to);
        else
            did = snprintf(out + n, cap - n, "%s%c%u", between, w->of, (unsigned)w->from);
        if (did < 0 || (size_t)did >= cap - n) return 0u;
        n += (size_t)did;
    }
    return n;
}
