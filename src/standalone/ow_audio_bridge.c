/* OpenOutwars: what the simulation asks of the sounds (ow_sounds.h) gets to the
 * mixer (src/audio), and to the browser.
 *
 *   - 0x4AE6B4 sound_play                               ab_request
 *   - 0x4CCDE0 sound_submit, 0x4CCCD8 sound_update      ab_begins, ab_goes
 *   - 0x4CD044 sound_stop_request                       ab_ends
 *   - 0x4CD22C sound_sweep                              ab_sweep
 *   - 0x4B631C sound_play_named                         ab_speech
 *
 * The browser has no samples yet: it gets the requests as JSON and makes a tone
 * for each sort of sound (web/shell_hud_audio.js). */

#include "standalone/ow_render_scene.h"

#include "standalone/ow_combat.h"
#include "standalone/ow_proj_core.h"
#include "standalone/ow_sounds.h"

#if defined(OW_STANDALONE_HAVE_AUDIO) && OW_STANDALONE_HAVE_AUDIO
#include "audio/ow_audio.h"
#endif

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define AB_HEARD     20   /* as many can be heard at once (0xFA2690) */
#define AB_SPEECH    16   /* what is still to be said */
#define AB_WEB       64
#define AB_WEB_TONE  220  /* how long one of the browser's tones is taken to last, in milliseconds */

typedef struct ab_web_event {
    int32_t sfx_id;
    int32_t positional;
    int32_t pos[3];
    float   dist;
    float   pan;
    int32_t vol_pct;
} ab_web_event;

typedef struct ab_pair {
    int32_t id, who; /* id -1: nobody */
    int32_t left;    /* the browser's only */
} ab_pair;

enum { AB_NOTHING, AB_MISSION, AB_MENU };

struct ow_audio_bridge {
    int32_t       master_vol; /* 0..65534 (65534 = 100%) */

    /* What plays of the mission's music: how often each has begun, and that it still does */
    uint32_t      disc, file, around;
    uint8_t       disc_on, file_on, around_on;
    uint8_t       plays; /* of what the last one was: */
    int32_t       web_track; /* the browser is only told which track of the disc the mission has, once */

    ab_pair       heard[AB_HEARD];

    int32_t       speech[AB_SPEECH]; /* one after another; a woman's have 1 << 16 on top */
    uint32_t      said, to_say;
    int32_t       speaks; /* the place of the file that is being played, or -1 */

    /* From where it is heard */
    int32_t       listener_pos[3];
    int32_t       listener_axes[9]; /* to the right, ahead and up, each 4096 long */

    uint32_t      web_count;
    ab_web_event  web_queue[AB_WEB];
    ab_pair       web_heard[AB_WEB];
};

/* ---- to the mixer --------------------------------------------------------- */

#if defined(OW_STANDALONE_HAVE_AUDIO) && OW_STANDALONE_HAVE_AUDIO

static int32_t ab_find(const ow_audio_bridge *b, int32_t id, int32_t who)
{
    int32_t i;
    for (i = 0; i < AB_HEARD; i++)
        if (b->heard[i].id == id && b->heard[i].who == who) return i;
    return -1;
}

/* Whoever is over makes room for another. */
static void ab_sweep(ow_audio_bridge *b, const ow_audio_ctx *audio)
{
    int32_t i;
    for (i = 0; i < AB_HEARD; i++)
        if (b->heard[i].id >= 0 && !ow_audio_channel_is_active(audio, i)) b->heard[i].id = -1;
}

static void ab_begins(ow_audio_bridge *b, ow_audio_ctx *audio, ow_p3_sound_packet *pkt, int32_t id, int32_t most)
{
    int32_t i = pkt->key != OW_SOUND_NOBODY ? ab_find(b, id, pkt->key) : -1, now = 0, room = -1;
    if (i >= 0) { /* his is heard already, and is where he is now */
        ow_audio_update_packet(audio, pkt);
        return;
    }
    for (i = AB_HEARD - 1; i >= 0; i--) {
        now += b->heard[i].id == id;
        if (b->heard[i].id < 0) room = i;
    }
    if (now >= most || room < 0) return;
    pkt->logical_ch = room;
    if (!ow_audio_start_packet(audio, pkt)) return;
    b->heard[room].id  = id;
    b->heard[room].who = pkt->key;
}

static void ab_goes(const ow_audio_bridge *b, ow_audio_ctx *audio, const ow_p3_sound_packet *pkt, int32_t id)
{
    if (ab_find(b, id, pkt->key) >= 0) ow_audio_update_packet(audio, pkt);
}

static void ab_ends(ow_audio_bridge *b, ow_audio_ctx *audio, const ow_p3_sound_packet *pkt, int32_t id)
{
    int32_t i;
    for (i = 0; i < AB_HEARD; i++) {
        if (b->heard[i].id != id || (pkt->key != OW_SOUND_NOBODY && b->heard[i].who != pkt->key)) continue;
        ow_audio_stop_packet(audio, pkt);
        b->heard[i].id = -1;
        if (pkt->key != OW_SOUND_NOBODY) return;
    }
}

static void ab_request(ow_audio_bridge *b, ow_audio_ctx *audio, const ow_sim_audio_event *ev)
{
    int32_t bank, index;
    const ow_sound_info *const sound = ow_sound_look_up(ev->sfx_id, &bank, &index);
    ow_p3_sound_packet pkt;
    if (sound == NULL || ev->muffled) return;
    memset(&pkt, 0, sizeof pkt);
    pkt.bank_sfx_id = index << 16 | bank;
    pkt.key         = ev->who;
    pkt.vol_pct     = ev->loud;
    pkt.min_dist    = ev->near_by;
    pkt.max_dist    = ev->far;
    pkt.scale_f32   = ev->fades;
    pkt.has_pos     = ev->positional;
    memcpy(pkt.pos, ev->pos, sizeof pkt.pos);
    if (ev->op == OW_SOUND_ENDS)
        ab_ends(b, audio, &pkt, ev->sfx_id);
    else if (ev->op == OW_SOUND_GOES)
        ab_goes(b, audio, &pkt, ev->sfx_id);
    else
        ab_begins(b, audio, &pkt, ev->sfx_id, sound->most);
}

/* All voices share one channel of the mixer, on which they wait for each other. */
static void ab_speech(ow_audio_bridge *b, ow_audio_ctx *audio)
{
    if (b->speaks >= 0 && ow_audio_voice_is_done(audio)) {
        ow_audio_voice_free(audio, b->speaks);
        b->speaks = -1;
    }
    while (b->speaks < 0 && b->said != b->to_say) {
        const int32_t what = b->speech[b->said++ % AB_SPEECH], slot = 600;
        char file[OW_VOICE_FILE];
        if (!ow_voice_file(what & 0xFFFF, what >> 16, file)) continue;
        b->speaks = ow_audio_voice_load(audio, file, slot);
        if (b->speaks >= 0) (void)ow_audio_voice_play(audio, slot);
    }
}

static void ab_hush(ow_audio_bridge *b, ow_audio_ctx *audio)
{
    if (b->speaks >= 0) {
        ow_audio_voice_stop(audio);
        ow_audio_voice_free(audio, b->speaks);
    }
    b->speaks = -1;
    b->said   = b->to_say;
}

static void ab_voice(ow_audio_bridge *b, ow_audio_ctx *audio, const ow_sim *sim, const ow_sim_audio_event *ev)
{
    if (ev->op == OW_SOUND_ENDS) {
        ab_hush(b, audio);
        return;
    }
    if (b->to_say - b->said >= AB_SPEECH) b->said++;
    b->speech[b->to_say++ % AB_SPEECH] = ev->sfx_id | (sim->player.combat.gender != 0 ? 1 << 16 : 0);
}

static void ab_listen(const ow_audio_bridge *b, ow_audio_ctx *audio, int32_t loud)
{
    const int32_t *axes = b->listener_axes;
    ow_p3_listener lst;
    int k;
    memset(&lst, 0, sizeof lst);
    /* The mixer takes the view's offset, which is the camera's place with the
     * other sign (0x4AE960), and its basis: to the right, down and ahead. */
    for (k = 0; k < 3; k++) {
        lst.offset[k]    = b->listener_pos[k] == INT32_MIN ? INT32_MAX : -b->listener_pos[k];
        lst.basis[k]     = axes[k];
        lst.basis[3 + k] = -axes[6 + k];
        lst.basis[6 + k] = axes[3 + k];
    }
    lst.master_vol = loud;
    ow_audio_refresh_listener(audio, &lst);
}

/* ---- the music and the ambience ------------------------------------------- */

static void ab_disc(ow_audio_bridge *b, ow_audio_ctx *audio, const ow_music *m)
{
    if (m->disc_on == 0u || b->disc != m->disc_starts) {
        const uint32_t track = m->disc_from & 0xFFu;
        const int32_t from = ow_music_disc_frames(m->disc_from);
        const int32_t to   = (m->disc_to & 0xFFu) == track ? ow_music_disc_frames(m->disc_to) : 0; /* or to its end */
        if (b->disc_on) (void)ow_audio_cd_command(audio, OW_CD_CMD_STOP, 0);
        b->disc    = m->disc_starts;
        b->disc_on = m->disc_on != 0u &&
                     ow_audio_disc_play(audio, (int32_t)track, (uint32_t)from, to > from ? (uint32_t)(to - from) : 0u) == 0;
    }
    ow_audio_disc_loud(audio, (float)(m->disc_loud > 0 ? m->disc_loud : 0) / 65535.0f);
}

/* One of the two files: the piece of that number, or none (-1) */
static void ab_file(ow_audio_ctx *audio, ow_audio_file which, uint32_t *begun, uint8_t *on, uint32_t starts, int32_t now,
                    const ow_music_piece *pieces, int32_t loud)
{
    if (now < 0 || *begun != starts) {
        if (*on) ow_audio_file_stop(audio, which);
        *begun = starts;
        *on    = now >= 0 && ow_audio_file_play(audio, which, pieces[now].file, 1) == 0;
    }
    ow_audio_file_loud(audio, which, (float)(loud > 0 ? loud : 0) / 127.0f);
}

static void ab_music(ow_audio_bridge *b, ow_audio_ctx *audio, const ow_sim *sim)
{
    const ow_music *m = &sim->music;
    ab_disc(b, audio, m);
    ab_file(audio, OW_AUDIO_FILE_MUSIC, &b->file, &b->file_on, m->file_starts, m->file_now, m->piece, m->file_loud);
    ab_file(audio, OW_AUDIO_FILE_AROUND, &b->around, &b->around_on, m->around_starts, m->around_now, m->around, m->around_loud);
}

/* A mission begins with nothing. */
static void ab_music_stops(ow_audio_bridge *b, ow_audio_ctx *audio)
{
    (void)ow_audio_cd_command(audio, OW_CD_CMD_STOP, 0);
    ow_audio_file_stop(audio, OW_AUDIO_FILE_MUSIC);
    ow_audio_file_stop(audio, OW_AUDIO_FILE_AROUND);
    b->disc = b->file = b->around = 0u;
    b->disc_on = b->file_on = b->around_on = 0u;
}

#endif /* OW_STANDALONE_HAVE_AUDIO */

/* ---- to the browser ------------------------------------------------------- */

/* What sort of tone it makes for that sound, or NULL: it has none for what goes
 * on and on */
static const char *ab_web_kind(int32_t id)
{
    static const struct {
        uint8_t     id;
        const char *kind;
    } kinds[] = {
        {0x47, "ui"},        {0x48, "explosion"}, {0x49, "fall"},      {0x4A, "weapon"},    {0x4B, "explosion"},
        {0x4C, "explosion"}, {0x4D, "explosion"}, {0x4E, "explosion"}, {0x4F, "explosion"}, {0x50, "weapon"},
        {0x52, "jetpack"},   {0x54, "explosion"}, {0x58, "mission"},   {0x5A, "mission"},   {0x5E, "pickup"},
        {0x5F, "ui"},        {0x60, "pickup"},    {0x61, "ui"},        {0x62, "weapon"},    {0x63, "pickup"},
        {0x65, "pickup"},    {0x66, "ui"},        {0x67, "mission"},   {0x68, "pickup"},    {0x69, "explosion"},
        {0x6E, "mission"},   {0x74, "weapon"},    {0x7A, "ui"},        {0x7F, "mission"},   {0x80, "glider"},
        {0x97, "weapon"},    {0x9D, "weapon"}
    };
    size_t i;
    for (i = 0u; i < sizeof kinds / sizeof kinds[0]; i++)
        if (kinds[i].id == id) return kinds[i].kind;
    if ((id >= 0x22 && id < 0x2E) || (id >= 0x34 && id < 0x47)) return "weapon";
    return id < 0x34 ? "hurt" : NULL;
}

/* Whether as many of it as there can be are still heard */
static int ab_web_is_heard(ow_audio_bridge *b, const ow_sim_audio_event *ev)
{
    int32_t bank, index, now = 0;
    const ow_sound_info *const sound = ow_sound_look_up(ev->sfx_id, &bank, &index);
    size_t i, room = 0u;
    if (sound == NULL) return 1;
    for (i = 0u; i < AB_WEB; i++) {
        const ab_pair *p = &b->web_heard[i];
        if (p->left < b->web_heard[room].left) room = i;
        if (p->left <= 0 || p->id != ev->sfx_id) continue;
        if (ev->who != OW_SOUND_NOBODY && p->who == ev->who) return 1;
        now++;
    }
    if (now >= sound->most) return 1;
    b->web_heard[room].id   = ev->sfx_id;
    b->web_heard[room].who  = ev->who;
    b->web_heard[room].left = AB_WEB_TONE;
    return 0;
}

static void ab_push_web_event(ow_audio_bridge *b, const ow_sim_audio_event *ev)
{
    ab_web_event w;
    if (ev->voice != 0u || ev->op != OW_SOUND_BEGINS || ab_web_kind(ev->sfx_id) == NULL || ab_web_is_heard(b, ev)) return;
    memset(&w, 0, sizeof w);
    w.sfx_id     = ev->sfx_id;
    w.positional = ev->positional != 0;
    memcpy(w.pos, ev->pos, sizeof w.pos);
    w.vol_pct    = ev->loud == OW_SOUND_AS_IT_IS ? 100 : ev->loud;
    if (ev->positional) {
        const float dx = (float)((int64_t)ev->pos[0] - (int64_t)b->listener_pos[0]);
        const float dy = (float)((int64_t)ev->pos[1] - (int64_t)b->listener_pos[1]);
        const float dz = (float)((int64_t)ev->pos[2] - (int64_t)b->listener_pos[2]);
        const int32_t *right = b->listener_axes;
        w.dist = sqrtf(dx * dx + dy * dy + dz * dz);
        if (w.dist > 1.0f) {
            w.pan = (dx * (float)right[0] + dy * (float)right[1] + dz * (float)right[2]) / (4096.0f * w.dist);
            if (w.pan < -1.0f) w.pan = -1.0f;
            if (w.pan > 1.0f) w.pan = 1.0f;
        }
    }
    if (b->web_count >= AB_WEB) {
        memmove(&b->web_queue[0], &b->web_queue[1], (AB_WEB - 1u) * sizeof b->web_queue[0]);
        b->web_count = AB_WEB - 1u;
    }
    b->web_queue[b->web_count++] = w;
}

/* ---- the interface -------------------------------------------------------- */

static void ab_forget(ow_audio_bridge *b)
{
    size_t i;
    for (i = 0u; i < AB_HEARD; i++) b->heard[i].id = -1;
    memset(b->web_heard, 0, sizeof b->web_heard);
}

int ow_audio_bridge_init(ow_audio_bridge **out_bridge)
{
    ow_audio_bridge *b;
    if (out_bridge == NULL) return -1;
    *out_bridge = NULL;

    b = (ow_audio_bridge *)calloc(1u, sizeof(ow_audio_bridge));
    if (b == NULL) return -1;

    b->master_vol = 65534;
    b->speaks     = -1;
    ab_forget(b);

    *out_bridge = b;
    return 0;
}

void ow_audio_bridge_shutdown(ow_audio_bridge *bridge)
{
    free(bridge);
}

void ow_audio_bridge_quiet(ow_audio_bridge *bridge, struct ow_audio_ctx *audio)
{
    if (bridge == NULL) return;
    ab_forget(bridge);
    bridge->web_count = 0u;
#if defined(OW_STANDALONE_HAVE_AUDIO) && OW_STANDALONE_HAVE_AUDIO
    if (audio != NULL) {
        ow_audio_flush_channels(audio, -1);
        ab_hush(bridge, audio);
    }
#else
    (void)audio;
#endif
}

/* What has been asked for in this frame */
static void ab_events(ow_audio_bridge *bridge, ow_sim *sim, struct ow_audio_ctx *audio, uint32_t dt_ms)
{
    ow_sim_audio_event evs[OW_SIM_MAX_AUDIO_EVENTS];
    const uint32_t n = ow_sim_drain_audio_events(sim, evs, OW_SIM_MAX_AUDIO_EVENTS);
    uint32_t i;
    for (i = 0u; i < AB_WEB; i++)
        if (bridge->web_heard[i].left > 0) bridge->web_heard[i].left -= (int32_t)dt_ms;
#if defined(OW_STANDALONE_HAVE_AUDIO) && OW_STANDALONE_HAVE_AUDIO
    if (audio != NULL) {
        ab_listen(bridge, audio, bridge->master_vol);
        ab_sweep(bridge, audio);
    }
#else
    (void)audio;
#endif
    for (i = 0u; i < n; i++) {
        ab_push_web_event(bridge, &evs[i]);
#if defined(OW_STANDALONE_HAVE_AUDIO) && OW_STANDALONE_HAVE_AUDIO
        if (audio == NULL) continue;
        if (evs[i].voice != 0u) {
            ab_voice(bridge, audio, sim, &evs[i]);
        } else if (evs[i].music != 0) { /* 0x4B4B83, 0x4B50F6 */
            ab_listen(bridge, audio, evs[i].music);
            ab_request(bridge, audio, &evs[i]);
            ab_listen(bridge, audio, bridge->master_vol);
        } else {
            ab_request(bridge, audio, &evs[i]);
        }
#endif
    }
}

void ow_audio_bridge_menu(ow_audio_bridge *bridge, ow_sim *sim, struct ow_audio_ctx *audio, uint32_t dt_ms)
{
    int first;
    if (bridge == NULL || sim == NULL) return;
    first         = bridge->plays != AB_MENU;
    bridge->plays = AB_MENU;
    if (first) ow_audio_bridge_quiet(bridge, audio);
#if defined(OW_STANDALONE_HAVE_AUDIO) && OW_STANDALONE_HAVE_AUDIO
    if (audio != NULL && first) ab_music_stops(bridge, audio);
    if (audio != NULL) ab_music(bridge, audio, sim);
#endif
    ab_events(bridge, sim, audio, dt_ms);
}

int ow_audio_bridge_on_mission_load(ow_audio_bridge *bridge, const ow_sim *sim,
                                    struct ow_audio_ctx *audio)
{
    if (bridge == NULL || sim == NULL) {
        return -1;
    }
    ow_audio_bridge_quiet(bridge, audio);
    bridge->web_track = (int32_t)(sim->music.piece[sim->music.on_disc].from & 0xFFu);

#if defined(OW_STANDALONE_HAVE_AUDIO) && OW_STANDALONE_HAVE_AUDIO
    if (audio != NULL) {
        const char *bank = ow_sound_bank(sim->mission.environment_stem);
        if (ow_audio_get_gry_bank(audio, 0u) == NULL) {
            (void)ow_audio_load_gry_bank(audio, 0u, "gry/oc.gry");
        }
        if (bank != NULL) {
            (void)ow_audio_load_gry_bank(audio, 1u, bank);
        } else {
            ow_audio_unload_gry_bank(audio, 1u);
        }
        (void)ow_audio_cd_command(audio, OW_CD_CMD_OPEN, 0);
        ab_music_stops(bridge, audio);
    }
#else
    (void)audio;
#endif

    return 0;
}

int ow_audio_bridge_sync(ow_audio_bridge *bridge, ow_sim *sim,
                         struct ow_audio_ctx *audio, uint32_t dt_ms)
{
    if (bridge == NULL || sim == NULL) {
        return 0;
    }

    bridge->plays = AB_MISSION;
    ow_sim_camera(sim, bridge->listener_pos, bridge->listener_axes);
    ab_events(bridge, sim, audio, dt_ms);
#if defined(OW_STANDALONE_HAVE_AUDIO) && OW_STANDALONE_HAVE_AUDIO
    if (audio != NULL) {
        ab_speech(bridge, audio);
        ab_music(bridge, audio, sim);
    }
#endif

    return 1;
}

int ow_audio_bridge_drain_web_events_json(ow_audio_bridge *bridge, ow_sim *sim,
                                          char *out_buf, size_t out_cap)
{
    size_t pos = 0u;
    int first = 1;
    uint32_t i;

    if (out_buf == NULL || out_cap < 3u) {
        return -1;
    }

    /* Also drain any unconsumed events directly from sim (supports callers that
     * drain WebAudio JSON without calling ow_audio_bridge_sync first). */
    if (bridge != NULL && sim != NULL) {
        ow_sim_audio_event evs[OW_SIM_MAX_AUDIO_EVENTS];
        uint32_t n;
        ow_sim_camera(sim, bridge->listener_pos, bridge->listener_axes);
        n = ow_sim_drain_audio_events(sim, evs, OW_SIM_MAX_AUDIO_EVENTS);
        for (i = 0u; i < n; i++) {
            ab_push_web_event(bridge, &evs[i]);
        }
    }

    out_buf[pos++] = '[';

    if (bridge != NULL) {
        if (bridge->web_track >= 2) {
            char tmp[160];
            int w = snprintf(tmp, sizeof(tmp),
                             "{\"kind\":\"music\",\"track\":%d,\"vol\":70,\"pan\":0.00,\"positional\":false}",
                             (int)bridge->web_track);
            if (w > 0 && pos + (size_t)w + 2u < out_cap) {
                memcpy(out_buf + pos, tmp, (size_t)w);
                pos += (size_t)w;
                first = 0;
                bridge->web_track = 0;
            }
        }

        {
            uint32_t drained = 0u;
            for (i = 0u; i < bridge->web_count; i++) {
                const ab_web_event *e = &bridge->web_queue[i];
                const char *const kind = ab_web_kind(e->sfx_id);
                char tmp[224];
                double d_safe = isfinite(e->dist) ? (double)e->dist : 0.0;
                double p_safe = isfinite(e->pan)  ? (double)e->pan  : 0.0;
                int w = snprintf(tmp, sizeof(tmp),
                                 "%s{\"kind\":\"%s\",\"sfx_id\":%d,"
                                 "\"positional\":%s,\"pos\":[%d,%d,%d],"
                                 "\"dist\":%.1f,\"pan\":%.2f,\"vol\":%d}",
                                 first ? "" : ",",
                                 kind != NULL ? kind : "",
                                 (int)e->sfx_id,
                                 e->positional ? "true" : "false",
                                 (int)e->pos[0], (int)e->pos[1], (int)e->pos[2],
                                 d_safe,
                                 p_safe,
                                 (int)e->vol_pct);
                if (w < 0 || pos + (size_t)w + 2u >= out_cap) {
                    break;
                }
                memcpy(out_buf + pos, tmp, (size_t)w);
                pos += (size_t)w;
                first = 0;
                drained++;
            }
            if (drained > 0u) {
                if (drained < bridge->web_count) {
                    memmove(&bridge->web_queue[0], &bridge->web_queue[drained],
                            (size_t)(bridge->web_count - drained) * sizeof(ab_web_event));
                    bridge->web_count -= drained;
                } else {
                    bridge->web_count = 0u;
                }
            }
        }
    }

    out_buf[pos++] = ']';
    out_buf[pos]   = '\0';
    return (int)pos;
}
