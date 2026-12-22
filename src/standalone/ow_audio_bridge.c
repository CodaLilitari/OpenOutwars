/* OpenOutwars Stage 2: 3D Positional Audio, Music & WebAudio JSON Bridge.
 *
 * Bridges deterministic simulation audio cues (sim->audio_events & sim->audio_queue)
 * and continuous thruster/glider loops to:
 *   1. Native Phase 3 3D QMixer/SDL3 audio (`ow_audio_ctx`, .GRY banks, Track02..31.ogg)
 *   2. Compact JSON cue stream (`ow_audio_bridge_drain_web_events_json`) for browser
 *      WebAudio spatial playback in `web/shell_hud_audio.js`.
 */

#include "standalone/ow_render_scene.h"

#include "standalone/ow_combat.h"
#include "standalone/ow_marine.h"

#if defined(OW_STANDALONE_HAVE_AUDIO) && OW_STANDALONE_HAVE_AUDIO
#include "audio/ow_audio.h"
#endif

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef OW_PI_F
#define OW_PI_F 3.14159265358979323846f
#endif

#define OW_AB_WEB_QUEUE_CAP 64u
#define OW_AB_KEY_JETPACK   0x4A455401
#define OW_AB_KEY_GLIDER    0x474C4401
#define OW_AB_LINE_SLOT     20000 /* of this and the next three: lines can overlap */

typedef struct ow_ab_web_event {
    uint32_t kind;
    int32_t  sfx_id;
    int32_t  param;
    int32_t  positional;
    int32_t  pos[3];
    float    dist;
    float    pan;
    int32_t  vol_pct;
} ow_ab_web_event;

struct ow_audio_bridge {
    const ow_vfs   *vfs;
    int32_t         master_vol; /* 0..65534 (65534 = 100%) */
    int32_t         current_track;
    int             music_cue_pending;
    char            current_mission[OW_MIS_LABEL_CAP];

    /* Continuous flight loop tracking */
    int             jetpack_playing;
    int             glider_playing;
    int             glider_stalled_prev;
    uint32_t        jetpack_web_accum_ms;
    uint32_t        glider_web_accum_ms;
    int32_t         next_key;
    uint32_t        lines; /* how many of the squadmates' have been played */

    /* Last known listener snapshot for WebAudio pan/dist computation */
    int32_t         listener_pos[3];
    float           listener_yaw_deg;

    /* Pending WebAudio cue ring (drained by ow_audio_bridge_drain_web_events_json) */
    uint32_t        web_count;
    ow_ab_web_event web_queue[OW_AB_WEB_QUEUE_CAP];
};

/* ---------------------------------------------------------------------------
 * Mission Bank & Soundtrack Track Mapping
 * --------------------------------------------------------------------------- */

static int ab_starts_with_ci(const char *s, const char *prefix)
{
    if (s == NULL || prefix == NULL) return 0;
    while (*prefix != '\0') {
        if (*s == '\0') return 0;
        if (tolower((unsigned char)*s) != tolower((unsigned char)*prefix)) return 0;
        s++;
        prefix++;
    }
    return 1;
}

/* Parse the first multi-digit decimal number inside mission stem (safe at NUL). */
static int ab_parse_mission_num(const char *s)
{
    int val = 0;
    int saw = 0;
    if (s == NULL) return 0;
    while (*s != '\0' && (*s < '0' || *s > '9')) {
        s++;
    }
    while (*s >= '0' && *s <= '9') {
        saw = 1;
        if (val < 10000) {
            val = val * 10 + (*s - '0');
        }
        s++;
    }
    return saw ? val : 0;
}

static int32_t ab_select_music_track(const ow_sim *sim)
{
    const char *m;
    int num, idx;
    if (sim == NULL) return 2;
    if (sim->mission.atmo_raw.cd_track >= 2 && sim->mission.atmo_raw.cd_track <= 31) {
        return (int32_t)sim->mission.atmo_raw.cd_track;
    }
    m = sim->mission_name;
    num = ab_parse_mission_num(m);
    idx = (num > 0) ? (num - 1) : 0;
    if (ab_starts_with_ci(m, "mik"))   return 2 + (idx % 5);
    if (ab_starts_with_ci(m, "oasis")) return 3 + (idx % 7);
    if (ab_starts_with_ci(m, "anub"))  return 10 + (idx % 5);
    if (ab_starts_with_ci(m, "rag"))   return 15 + (idx % 6);
    if (ab_starts_with_ci(m, "jug"))   return 21 + (idx % 3);
    if (ab_starts_with_ci(m, "dead"))  return 24 + (idx % 4);
    if (ab_starts_with_ci(m, "ia01"))  return 28;
    return 2;
}

#if defined(OW_STANDALONE_HAVE_AUDIO) && OW_STANDALONE_HAVE_AUDIO
static const char *ab_select_mission_gry(const ow_sim *sim)
{
    const char *m;
    if (sim == NULL) return NULL;
    m = sim->mission_name;
    if (ab_starts_with_ci(m, "oasis2") || ab_starts_with_ci(m, "o2")) return "gry/o2.gry";
    if (ab_starts_with_ci(m, "oasis5") || ab_starts_with_ci(m, "o5")) return "gry/o5.gry";
    if (ab_starts_with_ci(m, "oasis7") || ab_starts_with_ci(m, "o7")) return "gry/o7.gry";
    if (ab_starts_with_ci(m, "anub02") || ab_starts_with_ci(m, "a2")) return "gry/a2.gry";
    if (ab_starts_with_ci(m, "rag01")  || ab_starts_with_ci(m, "r1")) return "gry/r1.gry";
    if (ab_starts_with_ci(m, "rag02")  || ab_starts_with_ci(m, "r2")) return "gry/r2.gry";
    if (ab_starts_with_ci(m, "rag06")  || ab_starts_with_ci(m, "r6")) return "gry/r6.gry";
    if (ab_starts_with_ci(m, "jug01")  || ab_starts_with_ci(m, "j1")) return "gry/j1.gry";
    if (ab_starts_with_ci(m, "dead04") || ab_starts_with_ci(m, "d4")) return "gry/d4.gry";
    return NULL;
}

/* Map typed audio event -> valid packed bank_sfx_id in bank 0 (oc.gry). */
static int32_t ab_map_event_to_bank_sfx(const ow_audio_ctx *audio,
                                        const ow_sim_audio_event *ev)
{
    const ow_gry_bank *b0 = ow_audio_get_gry_bank(audio, 0u);
    uint32_t idx = 0u;

    if (b0 == NULL || b0->num_sfx == 0u) {
        return -1;
    }

    if (ev->sfx_id >= 0) {
        /* Support either raw oc.gry SFX index or pre-packed (sfx<<16)|bank_id */
        if ((ev->sfx_id & 0xFFFF0000) != 0) {
            return ev->sfx_id;
        }
        idx = (uint32_t)ev->sfx_id % b0->num_sfx;
        return (int32_t)(((idx & 0x7FFFu) << 16u) | (uint32_t)b0->bank_id);
    }

    switch (ev->kind) {
    case OW_SFX_EVT_WEAPON:
        switch (ev->param) {
        case OW_WEAP_PULSE_RIFLE:     idx = 0u;  break;
        case OW_WEAP_AUTO_RIFLE:      idx = 1u;  break;
        case OW_WEAP_FRAG_GRENADE:    idx = 6u;  break;
        case OW_WEAP_GUIDED_MISSILE:  idx = 8u;  break;
        case OW_WEAP_FLECHETTE:       idx = 3u;  break;
        case OW_WEAP_ROCKET_POD:      idx = 9u;  break;
        case OW_WEAP_FLAMETHROWER:    idx = 14u; break;
        case OW_WEAP_PLASMA_CANNON:   idx = 16u; break;
        case OW_WEAP_NAPALM_GRENADE:  idx = 18u; break;
        default:                      idx = (uint32_t)(ev->param >= 0 ? ev->param : 0) % 24u; break;
        }
        break;
    case OW_SFX_EVT_EXPLOSION: idx = 26u; break;
    case OW_SFX_EVT_HURT:      idx = 42u; break;
    case OW_SFX_EVT_FALL:      idx = 0x49u; break; /* retail fall hurt SFX 0x49 */
    case OW_SFX_EVT_JETPACK:   idx = 0x52u; break; /* retail jetpack SFX 0x52 */
    case OW_SFX_EVT_GLIDER:    idx = 0x80u; break; /* retail glider stall warning 0x80 */
    case OW_SFX_EVT_PICKUP:    idx = 52u; break;
    case OW_SFX_EVT_FLAG:      idx = 56u; break;
    case OW_SFX_EVT_UI:        idx = 60u; break;
    case OW_SFX_EVT_MISSION:
    default:                   idx = 64u; break;
    }

    idx %= b0->num_sfx;
    return (int32_t)(((idx & 0x7FFFu) << 16u) | (uint32_t)b0->bank_id);
}

static void ab_play_native_event(ow_audio_bridge *bridge, ow_audio_ctx *audio,
                                 const ow_sim_audio_event *ev)
{
    ow_p3_sound_packet pkt;
    int32_t bank_sfx;

    if (audio == NULL || ev == NULL || ev->kind == OW_SFX_EVT_NONE) {
        return;
    }
    if (ev->kind == OW_SFX_EVT_VOICE) {
        char file[OW_MARINE_LINE_FILE];
        int32_t strings[3];
        const int32_t slot = OW_AB_LINE_SLOT + (int32_t)(bridge->lines++ % 4u);
        (void)ow_marine_line_show(ev->sfx_id, file, strings);
        if (ow_audio_voice_load(audio, file, slot) >= 0)
            (void)ow_audio_voice_play(audio, slot);
        return;
    }
    bank_sfx = ab_map_event_to_bank_sfx(audio, ev);
    if (bank_sfx < 0) {
        return;
    }

    memset(&pkt, 0, sizeof(pkt));
    pkt.bank_sfx_id = bank_sfx;
    pkt.key         = (bridge->next_key++ & 0x7FFF) + 1;
    pkt.logical_ch  = (int32_t)ev->kind;
    pkt.vol_pct     = (ev->vol_pct > 0 && ev->vol_pct <= 100)
                    ? ((ev->vol_pct >= 100) ? 99 : ev->vol_pct) : 99;
    pkt.min_dist    = 300;
    pkt.max_dist    = (ev->kind == OW_SFX_EVT_EXPLOSION) ? 28000 : 16000;
    pkt.scale_f32   = 1.0f;
    pkt.has_pos     = ev->positional ? 1 : 0;
    pkt.pos[0]      = ev->pos[0];
    pkt.pos[1]      = ev->pos[1];
    pkt.pos[2]      = ev->pos[2];
    pkt.flags       = ev->positional ? OW_QMIX_FLAG_CULL_AT_MAX : OW_QMIX_FLAG_NON_POSITIONAL;

    (void)ow_audio_start_packet(audio, &pkt);
}
#endif

/* ---------------------------------------------------------------------------
 * WebAudio Spatial Event Ring Buffer Helpers
 * --------------------------------------------------------------------------- */

static void ab_push_web_event(ow_audio_bridge *bridge, const ow_sim_audio_event *ev)
{
    ow_ab_web_event w;
    float dist = 0.0f;
    float pan  = 0.0f;

    if (bridge == NULL || ev == NULL || ev->kind == OW_SFX_EVT_NONE) {
        return;
    }

    if (ev->positional) {
        float dx = (float)((int64_t)ev->pos[0] - (int64_t)bridge->listener_pos[0]);
        float dy = (float)((int64_t)ev->pos[1] - (int64_t)bridge->listener_pos[1]);
        float dz = (float)((int64_t)ev->pos[2] - (int64_t)bridge->listener_pos[2]);
        float yaw_d = isfinite(bridge->listener_yaw_deg) ? bridge->listener_yaw_deg : 0.0f;
        float yaw_r = fmodf(yaw_d, 360.0f) * (OW_PI_F / 180.0f);
        float rx = cosf(yaw_r);
        float ry = -sinf(yaw_r);
        dist = sqrtf(dx * dx + dy * dy + dz * dz);
        if (!isfinite(dist) || dist < 0.0f) {
            dist = 0.0f;
        } else if (dist > 1e9f) {
            dist = 1e9f;
        }
        if (dist > 1.0f) {
            pan = (dx * rx + dy * ry) / dist;
            if (!isfinite(pan)) pan = 0.0f;
            if (pan < -1.0f) pan = -1.0f;
            if (pan > 1.0f)  pan = 1.0f;
        }
    }

    memset(&w, 0, sizeof(w));
    w.kind       = ev->kind;
    w.sfx_id     = ev->sfx_id;
    w.param      = ev->param;
    w.positional = ev->positional ? 1 : 0;
    w.pos[0]     = ev->pos[0];
    w.pos[1]     = ev->pos[1];
    w.pos[2]     = ev->pos[2];
    w.dist       = dist;
    w.pan        = pan;
    w.vol_pct    = (ev->vol_pct > 0 && ev->vol_pct <= 100) ? ev->vol_pct : 100;

    if (bridge->web_count < OW_AB_WEB_QUEUE_CAP) {
        bridge->web_queue[bridge->web_count++] = w;
    } else {
        memmove(&bridge->web_queue[0], &bridge->web_queue[1],
                (OW_AB_WEB_QUEUE_CAP - 1u) * sizeof(ow_ab_web_event));
        bridge->web_queue[OW_AB_WEB_QUEUE_CAP - 1u] = w;
    }
}

static const char *ab_kind_name(uint32_t kind)
{
    switch (kind) {
    case OW_SFX_EVT_MISSION:   return "mission";
    case OW_SFX_EVT_WEAPON:    return "weapon";
    case OW_SFX_EVT_EXPLOSION: return "explosion";
    case OW_SFX_EVT_HURT:      return "hurt";
    case OW_SFX_EVT_FALL:      return "fall";
    case OW_SFX_EVT_JETPACK:   return "jetpack";
    case OW_SFX_EVT_GLIDER:    return "glider";
    case OW_SFX_EVT_PICKUP:    return "pickup";
    case OW_SFX_EVT_FLAG:      return "flag";
    case OW_SFX_EVT_UI:        return "ui";
    case OW_SFX_EVT_VOICE:     return "voice";
    default:                   return "none";
    }
}

/* ---------------------------------------------------------------------------
 * Public API
 * --------------------------------------------------------------------------- */

int ow_audio_bridge_init(ow_audio_bridge **out_bridge, const ow_vfs *vfs)
{
    ow_audio_bridge *b;
    if (out_bridge == NULL) return -1;
    *out_bridge = NULL;

    b = (ow_audio_bridge *)calloc(1u, sizeof(ow_audio_bridge));
    if (b == NULL) return -1;

    b->vfs           = vfs;
    b->master_vol    = 65534;
    b->current_track = 0;
    b->next_key      = 1;

    *out_bridge = b;
    return 0;
}

void ow_audio_bridge_shutdown(ow_audio_bridge *bridge)
{
    free(bridge);
}

int ow_audio_bridge_on_mission_load(ow_audio_bridge *bridge, const ow_sim *sim,
                                    struct ow_audio_ctx *audio)
{
    int32_t track;
    if (bridge == NULL || sim == NULL) {
        return -1;
    }

    track = ab_select_music_track(sim);
    bridge->current_track       = track;
    bridge->music_cue_pending   = 1;
    bridge->jetpack_playing     = 0;
    bridge->glider_playing      = 0;
    bridge->glider_stalled_prev = 0;
    snprintf(bridge->current_mission, sizeof(bridge->current_mission), "%s",
             sim->mission_name[0] ? sim->mission_name : "unknown");

#if defined(OW_STANDALONE_HAVE_AUDIO) && OW_STANDALONE_HAVE_AUDIO
    if (audio != NULL) {
        const char *m_gry = ab_select_mission_gry(sim);
        ow_audio_flush_channels(audio, -1);
        if (ow_audio_get_gry_bank(audio, 0u) == NULL) {
            (void)ow_audio_load_gry_bank(audio, 0u, "gry/oc.gry");
        }
        if (m_gry != NULL) {
            (void)ow_audio_load_gry_bank(audio, 1u, m_gry);
        } else {
            ow_audio_unload_gry_bank(audio, 1u);
        }
        (void)ow_audio_cd_command(audio, OW_CD_CMD_OPEN, 0);
        (void)ow_audio_cd_command(audio, OW_CD_CMD_SET_LOOP, 1);
        (void)ow_audio_cd_command(audio, OW_CD_CMD_PLAY_RANGE, track);
    }
#else
    (void)audio;
#endif

    return 0;
}

int ow_audio_bridge_sync(ow_audio_bridge *bridge, ow_sim *sim,
                         struct ow_audio_ctx *audio, uint32_t dt_ms)
{
    ow_sim_audio_event evs[OW_SIM_MAX_AUDIO_EVENTS];
    int32_t legacy_cues[OW_SIM_AUDIO_QUEUE_CAP];
    uint32_t n_ev, n_leg, i;
    int jet_active, glider_active;

    if (bridge == NULL || sim == NULL) {
        return 0;
    }

    bridge->listener_pos[0]  = sim->player.pos[0];
    bridge->listener_pos[1]  = sim->player.pos[1];
    bridge->listener_pos[2]  = sim->player.pos[2];
    bridge->listener_yaw_deg = isfinite(sim->player.yaw_deg) ? sim->player.yaw_deg : 0.0f;

#if defined(OW_STANDALONE_HAVE_AUDIO) && OW_STANDALONE_HAVE_AUDIO
    if (audio != NULL) {
        ow_p3_listener lst;
        float yaw_r = fmodf(bridge->listener_yaw_deg, 360.0f) * (OW_PI_F / 180.0f);
        int32_t sx = (int32_t)lroundf(sinf(yaw_r) * 4096.0f);
        int32_t cy = (int32_t)lroundf(cosf(yaw_r) * 4096.0f);

        memset(&lst, 0, sizeof(lst));
        /* QMixer view_offset is negated camera position (ow_qmix_sync_listener negates back). */
        lst.offset[0]  = (sim->player.pos[0] == INT32_MIN) ? INT32_MAX : -sim->player.pos[0];
        lst.offset[1]  = (sim->player.pos[1] == INT32_MIN) ? INT32_MAX : -sim->player.pos[1];
        lst.offset[2]  = (sim->player.pos[2] == INT32_MIN) ? INT32_MAX : -sim->player.pos[2];
        lst.basis[0]   = cy;  lst.basis[1] = -sx; lst.basis[2] = 0;
        lst.basis[3]   = sx;  lst.basis[4] =  cy; lst.basis[5] = 0;
        lst.basis[6]   = 0;   lst.basis[7] =   0; lst.basis[8] = 4096;
        lst.master_vol = bridge->master_vol;
        ow_audio_refresh_listener(audio, &lst);
        (void)ow_audio_cd_command(audio, OW_CD_CMD_STATUS, 0);
    }
#else
    (void)audio;
#endif

    /* Drain legacy queue (sim_push_audio already mirrors into audio_events, so just clear queue) */
    n_leg = ow_sim_drain_audio_cues(sim, legacy_cues, OW_SIM_AUDIO_QUEUE_CAP);
    (void)n_leg;

    /* Drain typed Stage 2 audio events */
    n_ev = ow_sim_drain_audio_events(sim, evs, OW_SIM_MAX_AUDIO_EVENTS);
    for (i = 0u; i < n_ev; i++) {
        ab_push_web_event(bridge, &evs[i]);
#if defined(OW_STANDALONE_HAVE_AUDIO) && OW_STANDALONE_HAVE_AUDIO
        ab_play_native_event(bridge, audio, &evs[i]);
#endif
    }

    /* Continuous Jetpack thrust hum (SFX 0x52) & Glider wind / stall warning (0x80) */
    jet_active = (sim->loaded && sim->player.hp > 0 && !sim->player.grounded &&
                  sim->player.jets_enabled && sim->player.jet_fuel > 0 &&
                  ((ow_sim_resolve_actions(&sim->input) & OW_SIM_ACT_JUMP) != 0u));
    glider_active = (sim->loaded && sim->player.hp > 0 && sim->player.combat.glider_active);

    if (jet_active) {
        bridge->jetpack_web_accum_ms += dt_ms;
        if (!bridge->jetpack_playing || bridge->jetpack_web_accum_ms >= 220u) {
            ow_sim_audio_event jev;
            memset(&jev, 0, sizeof(jev));
            jev.kind       = OW_SFX_EVT_JETPACK;
            jev.sfx_id     = 0x52;
            jev.param      = sim->player.jet_fuel;
            jev.positional = 0;
            jev.vol_pct    = 65;
            ab_push_web_event(bridge, &jev);
            bridge->jetpack_web_accum_ms = 0u;
#if defined(OW_STANDALONE_HAVE_AUDIO) && OW_STANDALONE_HAVE_AUDIO
            if (audio != NULL && !bridge->jetpack_playing) {
                int32_t bsid = ab_map_event_to_bank_sfx(audio, &jev);
                if (bsid >= 0) {
                    ow_p3_sound_packet pkt;
                    memset(&pkt, 0, sizeof(pkt));
                    pkt.bank_sfx_id = bsid;
                    pkt.key         = OW_AB_KEY_JETPACK;
                    pkt.logical_ch  = (int32_t)OW_SFX_EVT_JETPACK;
                    pkt.vol_pct     = 65;
                    pkt.flags       = OW_QMIX_FLAG_NON_POSITIONAL;
                    (void)ow_audio_start_packet(audio, &pkt);
                }
            }
#endif
        }
        bridge->jetpack_playing = 1;
    } else if (bridge->jetpack_playing) {
        bridge->jetpack_playing      = 0;
        bridge->jetpack_web_accum_ms = 0u;
#if defined(OW_STANDALONE_HAVE_AUDIO) && OW_STANDALONE_HAVE_AUDIO
        if (audio != NULL) {
            ow_p3_sound_packet pkt;
            ow_sim_audio_event jev;
            memset(&jev, 0, sizeof(jev));
            jev.kind   = OW_SFX_EVT_JETPACK;
            jev.sfx_id = 0x52;
            memset(&pkt, 0, sizeof(pkt));
            pkt.bank_sfx_id = ab_map_event_to_bank_sfx(audio, &jev);
            pkt.key         = OW_AB_KEY_JETPACK;
            if (pkt.bank_sfx_id >= 0) {
                ow_audio_stop_packet(audio, &pkt);
            }
        }
#endif
    }

    if (glider_active) {
        int stalled = sim->player.combat.glider_stalled ? 1 : 0;
        bridge->glider_web_accum_ms += dt_ms;
        if (!bridge->glider_playing || (stalled && !bridge->glider_stalled_prev) ||
            bridge->glider_web_accum_ms >= 350u) {
            ow_sim_audio_event gev;
            memset(&gev, 0, sizeof(gev));
            gev.kind       = OW_SFX_EVT_GLIDER;
            gev.sfx_id     = 0x80;
            gev.param      = stalled ? 1 : 0;
            gev.positional = 0;
            gev.vol_pct    = stalled ? 90 : 45;
            ab_push_web_event(bridge, &gev);
            bridge->glider_web_accum_ms = 0u;
#if defined(OW_STANDALONE_HAVE_AUDIO) && OW_STANDALONE_HAVE_AUDIO
            if (stalled && !bridge->glider_stalled_prev) {
                ab_play_native_event(bridge, audio, &gev);
            }
#endif
        }
        bridge->glider_playing      = 1;
        bridge->glider_stalled_prev = stalled;
    } else {
        bridge->glider_playing      = 0;
        bridge->glider_stalled_prev = 0;
        bridge->glider_web_accum_ms = 0u;
    }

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
        bridge->listener_pos[0]  = sim->player.pos[0];
        bridge->listener_pos[1]  = sim->player.pos[1];
        bridge->listener_pos[2]  = sim->player.pos[2];
        bridge->listener_yaw_deg = isfinite(sim->player.yaw_deg) ? sim->player.yaw_deg : 0.0f;
        n = ow_sim_drain_audio_events(sim, evs, OW_SIM_MAX_AUDIO_EVENTS);
        for (i = 0u; i < n; i++) {
            ab_push_web_event(bridge, &evs[i]);
        }
    }

    out_buf[pos++] = '[';

    if (bridge != NULL) {
        if (bridge->music_cue_pending && bridge->current_track >= 2) {
            char tmp[160];
            int w = snprintf(tmp, sizeof(tmp),
                             "{\"kind\":\"music\",\"track\":%d,\"vol\":70,\"pan\":0.00,\"positional\":false}",
                             (int)bridge->current_track);
            if (w > 0 && pos + (size_t)w + 2u < out_cap) {
                memcpy(out_buf + pos, tmp, (size_t)w);
                pos += (size_t)w;
                first = 0;
                bridge->music_cue_pending = 0;
            }
        }

        {
            uint32_t drained = 0u;
            for (i = 0u; i < bridge->web_count; i++) {
                const ow_ab_web_event *e = &bridge->web_queue[i];
                char tmp[224];
                double d_safe = isfinite(e->dist) ? (double)e->dist : 0.0;
                double p_safe = isfinite(e->pan)  ? (double)e->pan  : 0.0;
                int w = snprintf(tmp, sizeof(tmp),
                                 "%s{\"kind\":\"%s\",\"sfx_id\":%d,\"param\":%d,"
                                 "\"positional\":%s,\"pos\":[%d,%d,%d],"
                                 "\"dist\":%.1f,\"pan\":%.2f,\"vol\":%d}",
                                 first ? "" : ",",
                                 ab_kind_name(e->kind),
                                 (int)e->sfx_id,
                                 (int)e->param,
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
                            (size_t)(bridge->web_count - drained) * sizeof(ow_ab_web_event));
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
