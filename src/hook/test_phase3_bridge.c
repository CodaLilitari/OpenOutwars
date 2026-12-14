/* Watcom C unit tests for the 32-bit Phase 2 <-> Phase 3 runtime bridge
 * (src/hook/phase3_bridge.c), including the C IDirectPlay3A COM vtable. */

#include "phase3_bridge.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

static int g_failures = 0;

static void check_i(const char *label, int32_t got, int32_t want)
{
    if (got != want) {
        fprintf(stderr, "FAIL %s: got %ld, want %ld\n",
                label, (long)got, (long)want);
        g_failures++;
    }
}

static void check_u(const char *label, uint32_t got, uint32_t want)
{
    if (got != want) {
        fprintf(stderr, "FAIL %s: got %lu (0x%lX), want %lu (0x%lX)\n",
                label, (unsigned long)got, (unsigned long)got,
                (unsigned long)want, (unsigned long)want);
        g_failures++;
    }
}

static void check_f(const char *label, float got, float want)
{
    float d = got - want;
    if (d < 0.0f) d = -d;
    if (d > 0.01f) {
        fprintf(stderr, "FAIL %s: got %.4f, want %.4f\n",
                label, (double)got, (double)want);
        g_failures++;
    }
}

static void check_str(const char *label, const char *got, const char *want)
{
    if (got == NULL || want == NULL || strcmp(got, want) != 0) {
        fprintf(stderr, "FAIL %s: got \"%s\", want \"%s\"\n",
                label, got ? got : "(null)", want ? want : "(null)");
        g_failures++;
    }
}

/* ---------------------------------------------------------------------------
 * Fake env table & mock ow_phase3_api implementation
 * --------------------------------------------------------------------------- */

typedef struct env_kv {
    const char *k;
    const char *v;
} env_kv;

static const char *OW_P3_CALL fake_getenv(const char *name, void *ctx)
{
    const env_kv *tab = (const env_kv *)ctx;
    if (tab == NULL || name == NULL) {
        return NULL;
    }
    while (tab->k != NULL) {
        if (strcmp(tab->k, name) == 0) {
            return tab->v;
        }
        tab++;
    }
    return NULL;
}

static uint32_t g_log_count = 0u;
static char     g_last_log[384];

static void mock_log(const char *line)
{
    size_t n;
    g_log_count++;
    if (line == NULL) {
        g_last_log[0] = '\0';
        return;
    }
    n = strlen(line);
    if (n >= sizeof(g_last_log)) {
        n = sizeof(g_last_log) - 1u;
    }
    memcpy(g_last_log, line, n);
    g_last_log[n] = '\0';
}

/* Mock state counters */
typedef struct mock_state {
    int32_t  init_calls;
    int32_t  shutdown_calls;
    int32_t  vfs_mounts;
    int32_t  vfs_resolves;
    char     last_vfs_rel[256];

    int32_t  ren_inits;
    int32_t  ren_clears;
    int32_t  ren_tex_uploads;
    uint32_t last_tex_slot;
    uint32_t last_tex_is565;
    int32_t  ren_atmo_sets;
    ow_p3_atmosphere last_atmo;
    int32_t  ren_begins;
    int32_t  ren_packets;
    uint32_t last_pkt_bytes;
    uint8_t  last_pkt[256];
    int32_t  ren_2d_uploads;
    int32_t  ren_2d_clears;
    int32_t  ren_ends;
    int32_t  ren_presents;

    int32_t  aud_inits;
    int32_t  aud_banks;
    int32_t  aud_starts;
    int32_t  aud_updates;
    int32_t  aud_stops;
    int32_t  aud_flushes;
    int32_t  aud_listeners;
    int32_t  aud_voice_loads;
    int32_t  aud_voice_plays;
    int32_t  aud_voice_stops;
    int32_t  aud_voice_frees;
    int32_t  aud_cds;
    uint32_t last_cd_cmd;
    int32_t  last_cd_arg;
    ow_p3_sound_packet last_snd;
    ow_p3_listener last_lis;

    int32_t  inp_inits;
    int32_t  inp_pumps;

    int32_t  net_inits;
    int32_t  net_hosts;
    int32_t  net_joins;
    int32_t  net_leaves;
    int32_t  net_sends;
    uint32_t last_send_peer;
    uint32_t last_send_len;
    uint32_t last_send_reliable;
    uint8_t  last_send_buf[64];
    int32_t  rx_ready;
    uint32_t rx_from;
    uint32_t rx_len;
    uint8_t  rx_payload[32];
} mock_state;

static mock_state g_mock;

static int32_t OW_P3_CALL m_init(const ow_phase3_config *cfg)
{
    (void)cfg;
    g_mock.init_calls++;
    return 0;
}
static void OW_P3_CALL m_shutdown(void) { g_mock.shutdown_calls++; }

static int32_t OW_P3_CALL m_vfs_mount(const char *base, const char *ov)
{
    (void)base; (void)ov;
    g_mock.vfs_mounts++;
    return 0;
}
static void OW_P3_CALL m_vfs_unmount(void) {}
static int32_t OW_P3_CALL m_vfs_resolve(const char *rel, char *out, uint32_t cap, int32_t *ov)
{
    g_mock.vfs_resolves++;
    strncpy(g_mock.last_vfs_rel, rel, sizeof(g_mock.last_vfs_rel) - 1u);
    g_mock.last_vfs_rel[sizeof(g_mock.last_vfs_rel) - 1u] = '\0';
    if (ov != NULL) *ov = 0;
    if (strcmp(rel, "MISN\\MIK01.MIS") == 0 || strcmp(rel, "misn/mik01.mis") == 0) {
        strncpy(out, "C:\\GOG\\misn\\Mik01.mis", cap - 1u);
        out[cap - 1u] = '\0';
        return 1;
    }
    return 0;
}
static int32_t OW_P3_CALL m_vfs_resolve_write(const char *rel, char *out, uint32_t cap)
{
    (void)rel; (void)out; (void)cap;
    return -1;
}

static int32_t OW_P3_CALL m_ren_init(void *hwnd, const ow_visual_switches *sw)
{
    (void)hwnd; (void)sw;
    g_mock.ren_inits++;
    return 0;
}
static void OW_P3_CALL m_ren_shutdown(void) {}
static int32_t OW_P3_CALL m_ren_resize(int32_t w, int32_t h) { (void)w; (void)h; return 0; }
static int32_t OW_P3_CALL m_ren_set_vmode(const ow_visual_switches *sw) { (void)sw; return 0; }
static void OW_P3_CALL m_ren_set_atmo(const ow_p3_atmosphere *a)
{
    g_mock.ren_atmo_sets++;
    if (a != NULL) g_mock.last_atmo = *a;
}
static int32_t OW_P3_CALL m_ren_upload_tex(uint32_t slot, const ow_p3_tex_desc *t)
{
    g_mock.ren_tex_uploads++;
    g_mock.last_tex_slot  = slot;
    g_mock.last_tex_is565 = t ? t->is_565 : 0u;
    return 0;
}
static void OW_P3_CALL m_ren_clear_tex(void) { g_mock.ren_clears++; }
static void OW_P3_CALL m_ren_begin(void) { g_mock.ren_begins++; }
static int32_t OW_P3_CALL m_ren_submit(const uint8_t *pkt, uint32_t bytes)
{
    g_mock.ren_packets++;
    g_mock.last_pkt_bytes = bytes;
    if (bytes <= sizeof(g_mock.last_pkt)) {
        memcpy(g_mock.last_pkt, pkt, bytes);
    }
    return 1;
}
static void OW_P3_CALL m_ren_2d(const uint16_t *px, int32_t w, int32_t h, int32_t pitch, int32_t tz)
{
    (void)w; (void)h; (void)pitch; (void)tz;
    if (px == NULL) g_mock.ren_2d_clears++;
    else            g_mock.ren_2d_uploads++;
}
static void OW_P3_CALL m_ren_end(void) { g_mock.ren_ends++; }
static void OW_P3_CALL m_ren_present(void) { g_mock.ren_presents++; }
static int32_t OW_P3_CALL m_ren_readback(uint8_t *dst, int32_t w, int32_t h) { (void)dst; (void)w; (void)h; return 0; }

static int32_t OW_P3_CALL m_inp_init(void) { g_mock.inp_inits++; return 0; }
static void OW_P3_CALL m_inp_shutdown(void) {}
static int32_t OW_P3_CALL m_inp_pump(void) { g_mock.inp_pumps++; return 1; }
static void OW_P3_CALL m_inp_dik(uint8_t keys[256])
{
    memset(keys, 0, 256u);
    keys[0x11] = 0x80u; /* DIK_W */
}
static uint32_t OW_P3_CALL m_inp_events(ow_p3_dik_event *evs, uint32_t max_e)
{
    if (max_e == 0u) return 0u;
    evs[0].dik_code  = 0x39u; /* DIK_SPACE */
    evs[0].pressed   = 0x80u;
    evs[0].timestamp = 12345u;
    return 1u;
}
static void OW_P3_CALL m_inp_ptr(ow_p3_pointer_state *p)
{
    p->rel_x   = -12;
    p->rel_y   = 7;
    p->wheel_y = 0;
    p->buttons = 5u; /* L + M */
}
static void OW_P3_CALL m_inp_pad(ow_p3_gamepad_state *p)
{
    memset(p, 0, sizeof(*p));
    p->connected    = 1u;
    p->buttons      = 0x00000005u; /* btn 0 & 2 */
    p->half_axes[0] = 200u;
    p->half_axes[3] = 128u;
    p->pov_angle    = 9000;
}
static int32_t OW_P3_CALL m_inp_reload(const char *p) { (void)p; return 0; }

static int32_t OW_P3_CALL m_aud_init(void) { g_mock.aud_inits++; return 0; }
static void OW_P3_CALL m_aud_shutdown(void) {}
static int32_t OW_P3_CALL m_aud_load_bank(uint32_t slot, const char *p) { (void)slot; (void)p; g_mock.aud_banks++; return 0; }
static void OW_P3_CALL m_aud_unload_bank(uint32_t slot) { (void)slot; }
static void OW_P3_CALL m_aud_listener(const ow_p3_listener *l) { g_mock.aud_listeners++; if (l) g_mock.last_lis = *l; }
static int32_t OW_P3_CALL m_aud_start(const ow_p3_sound_packet *p) { g_mock.aud_starts++; if (p) g_mock.last_snd = *p; return 1; }
static void OW_P3_CALL m_aud_update(const ow_p3_sound_packet *p) { g_mock.aud_updates++; if (p) g_mock.last_snd = *p; }
static void OW_P3_CALL m_aud_stop(const ow_p3_sound_packet *p) { g_mock.aud_stops++; if (p) g_mock.last_snd = *p; }
static void OW_P3_CALL m_aud_flush(int32_t ch) { (void)ch; g_mock.aud_flushes++; }
static int32_t OW_P3_CALL m_aud_vload(const char *p, int32_t s) { (void)p; (void)s; g_mock.aud_voice_loads++; return 0; }
static int32_t OW_P3_CALL m_aud_vplay(int32_t s) { (void)s; g_mock.aud_voice_plays++; return 0; }
static void OW_P3_CALL m_aud_vstop(void) { g_mock.aud_voice_stops++; }
static void OW_P3_CALL m_aud_vfree(int32_t s) { (void)s; g_mock.aud_voice_frees++; }
static int32_t OW_P3_CALL m_aud_vdone(void) { return 1; }
static int32_t OW_P3_CALL m_aud_cd(uint32_t c, int32_t a) { g_mock.aud_cds++; g_mock.last_cd_cmd = c; g_mock.last_cd_arg = a; return 0; }

static int32_t OW_P3_CALL m_net_init(int32_t b) { (void)b; g_mock.net_inits++; return 0; }
static void OW_P3_CALL m_net_shutdown(void) {}
static int32_t OW_P3_CALL m_net_host(const ow_p3_net_session_desc *d) { (void)d; g_mock.net_hosts++; return 0; }
static int32_t OW_P3_CALL m_net_discover(ow_p3_net_session_desc *list, uint32_t cap, uint32_t *cnt)
{
    if (cap > 0u && list != NULL) {
        memset(&list[0], 0, sizeof(list[0]));
        strcpy(list[0].name, "VesperaLAN");
        list[0].max_players = 8u;
        list[0].cur_players = 2u;
        list[0].flags = 0x44u;
    }
    if (cnt != NULL) *cnt = 1u;
    return 0;
}
static int32_t OW_P3_CALL m_net_join(const char *addr, const ow_p3_net_session_desc *d)
{
    (void)addr; (void)d;
    g_mock.net_joins++;
    return 0;
}
static void OW_P3_CALL m_net_leave(void) { g_mock.net_leaves++; }
static int32_t OW_P3_CALL m_net_send(uint32_t peer, const void *data, uint32_t len, uint32_t rel)
{
    g_mock.net_sends++;
    g_mock.last_send_peer     = peer;
    g_mock.last_send_len      = len;
    g_mock.last_send_reliable = rel;
    if (data != NULL && len <= sizeof(g_mock.last_send_buf)) {
        memcpy(g_mock.last_send_buf, data, len);
    }
    return 0;
}
static uint32_t OW_P3_CALL m_net_poll(ow_p3_net_event *evs, uint32_t cap)
{
    if (!g_mock.rx_ready || cap == 0u) {
        return 0u;
    }
    evs[0].type     = 3u;
    evs[0].peer_id  = g_mock.rx_from;
    evs[0].reliable = 1u;
    evs[0].data_len = g_mock.rx_len;
    evs[0].data     = g_mock.rx_payload;
    g_mock.rx_ready = 0;
    return 1u;
}
static uint32_t OW_P3_CALL m_net_local_id(void) { return 42u; }
static int32_t OW_P3_CALL m_net_dl(const char *u, const char *d) { (void)u; (void)d; return 0; }

static ow_phase3_api make_mock_api(void)
{
    ow_phase3_api a;
    memset(&a, 0, sizeof(a));
    a.abi_version    = OW_PHASE3_ABI_VERSION;
    a.struct_size    = (uint32_t)sizeof(a);
    a.version_string = "Mock Phase 3";
    a.init           = m_init;
    a.shutdown       = m_shutdown;
    a.vfs.mount         = m_vfs_mount;
    a.vfs.unmount       = m_vfs_unmount;
    a.vfs.resolve       = m_vfs_resolve;
    a.vfs.resolve_write = m_vfs_resolve_write;
    a.renderer.init              = m_ren_init;
    a.renderer.shutdown          = m_ren_shutdown;
    a.renderer.resize            = m_ren_resize;
    a.renderer.set_visual_mode   = m_ren_set_vmode;
    a.renderer.set_atmosphere    = m_ren_set_atmo;
    a.renderer.upload_texture    = m_ren_upload_tex;
    a.renderer.clear_textures    = m_ren_clear_tex;
    a.renderer.begin_frame       = m_ren_begin;
    a.renderer.submit_d3d_packet = m_ren_submit;
    a.renderer.upload_2d_rgb565  = m_ren_2d;
    a.renderer.end_frame         = m_ren_end;
    a.renderer.present           = m_ren_present;
    a.renderer.readback_rgba     = m_ren_readback;
    a.input.init            = m_inp_init;
    a.input.shutdown        = m_inp_shutdown;
    a.input.pump_events     = m_inp_pump;
    a.input.read_dik_state  = m_inp_dik;
    a.input.read_dik_events = m_inp_events;
    a.input.read_pointer    = m_inp_ptr;
    a.input.read_gamepad    = m_inp_pad;
    a.input.reload_bindings = m_inp_reload;
    a.audio.init             = m_aud_init;
    a.audio.shutdown         = m_aud_shutdown;
    a.audio.load_gry_bank    = m_aud_load_bank;
    a.audio.unload_gry_bank  = m_aud_unload_bank;
    a.audio.refresh_listener = m_aud_listener;
    a.audio.start_packet     = m_aud_start;
    a.audio.update_packet    = m_aud_update;
    a.audio.stop_packet      = m_aud_stop;
    a.audio.flush_channels   = m_aud_flush;
    a.audio.voice_load       = m_aud_vload;
    a.audio.voice_play       = m_aud_vplay;
    a.audio.voice_stop       = m_aud_vstop;
    a.audio.voice_free       = m_aud_vfree;
    a.audio.voice_is_done    = m_aud_vdone;
    a.audio.cd_command       = m_aud_cd;
    a.net.init             = m_net_init;
    a.net.shutdown         = m_net_shutdown;
    a.net.host             = m_net_host;
    a.net.discover         = m_net_discover;
    a.net.join             = m_net_join;
    a.net.leave            = m_net_leave;
    a.net.send             = m_net_send;
    a.net.poll             = m_net_poll;
    a.net.local_peer_id    = m_net_local_id;
    a.net.download_mission = m_net_dl;
    return a;
}

/* ---------------------------------------------------------------------------
 * Test Suites
 * --------------------------------------------------------------------------- */

static void test_legacy_default(void)
{
    static const env_kv empty_env[] = {
        { "OW_CAPTURE_DIR", "C:\\tmp\\cap" }, /* path alone must NOT opt in! */
        { NULL, NULL }
    };
    ow_p3_reset_for_test();
    g_log_count = 0u;
    ow_p3_probe_env_custom(mock_log, "C:\\GOG", fake_getenv, (void *)empty_env);
    check_i("legacy any_wanted", ow_p3_any_wanted(), 0);
    check_i("legacy vfs_active", ow_p3_vfs_active(), 0);
    check_i("legacy ren_active", ow_p3_ren_active(), 0);
    check_i("legacy audio_active", ow_p3_audio_active(), 0);
    check_i("legacy input_active", ow_p3_input_active(), 0);
    check_i("legacy net_active", ow_p3_net_active(), 0);
    check_i("legacy ensure_loaded", ow_p3_ensure_loaded(), 0);
    check_u("legacy dll_load_attempts", ow_p3_get_dll_load_attempts(), 0u);
    check_u("legacy log_count", g_log_count, 0u);
}

static void test_env_opt_in_no_dllmain_load(void)
{
    static const env_kv env[] = {
        { "OW_RENDERER",    "sdl3gpu" },
        { "OW_VISUAL_MODE", "enhanced" },
        { "OW_FOG_MODE",    "per_channel" },
        { "OW_RES",         "1920x1080" },
        { "OW_AUDIO",       "sdl3" },
        { "OW_INPUT",       "sdl3" },
        { "OW_NET",         "webrtc" },
        { "OW_VFS",         "casefold" },
        { "OW_TEX_DUMP_DIR","C:\\tmp\\tex" },
        { NULL, NULL }
    };
    const ow_phase3_config *cfg;
    const ow_visual_switches *sw;

    ow_p3_reset_for_test();
    g_log_count = 0u;
    ow_p3_probe_env_custom(mock_log, "C:\\GOG", fake_getenv, (void *)env);
    check_i("optin any_wanted", ow_p3_any_wanted(), 1);
    check_u("optin zero dll load in probe", ow_p3_get_dll_load_attempts(), 0u);
    check_u("optin logged once", g_log_count, 1u);

    cfg = ow_p3_get_config();
    sw  = ow_p3_get_visual_switches();
    check_i("optin renderer", cfg->renderer, OW_REN_SDL3GPU);
    check_i("optin audio", cfg->audio, OW_AUDIO_SDL3);
    check_i("optin input", cfg->input, OW_INPUT_SDL3);
    check_i("optin net", cfg->net, OW_NET_WEBRTC);
    check_i("optin vfs", cfg->vfs, OW_VFS_CASEFOLD);
    check_str("optin default game_dir", cfg->game_dir, "C:\\GOG");
    check_str("optin tex_dump_dir", cfg->tex_dump_dir, "C:\\tmp\\tex");

    check_i("optin sw preset", sw->preset, OW_VMODE_ENHANCED);
    check_i("optin sw fog override", sw->fog_mode, OW_FOG_PER_CHANNEL);
    check_i("optin sw filter", sw->filter_mode, OW_FILTER_ANISO);
    check_i("optin sw width", sw->width, 1920);
    check_i("optin sw height", sw->height, 1080);
    check_i("optin sw hd_tex", sw->hd_textures, 1);
}

static void test_packet_scaling(void)
{
    uint8_t pkt80[0x14 + 3 * 32];
    uint8_t out80[0x14 + 3 * 32];
    uint8_t pkt74[20];
    uint8_t out74[24];
    uint8_t bad[16];
    float f;
    int16_t s16;
    uint16_t u16;
    uint32_t sz;

    memset(pkt80, 0, sizeof(pkt80));
    pkt80[6] = 3u;
    pkt80[7] = 0x80u;
    f = 320.0f; memcpy(pkt80 + 0x14 + 0, &f, 4);
    f = 240.0f; memcpy(pkt80 + 0x14 + 4, &f, 4);
    f = 640.0f; memcpy(pkt80 + 0x14 + 32 + 0, &f, 4);
    f = 480.0f; memcpy(pkt80 + 0x14 + 32 + 4, &f, 4);

    check_u("pkt80 size", ow_p3_d3d_packet_bytes(pkt80), 0x14u + 96u);
    sz = ow_p3_scale_d3d_packet(pkt80, 0x14u + 96u, 640, 480, 1280, 720, out80, sizeof(out80));
    check_u("pkt80 scaled size", sz, 0x14u + 96u);
    memcpy(&f, out80 + 0x14 + 0, 4);  check_f("pkt80 v0 x", f, 640.0f);
    memcpy(&f, out80 + 0x14 + 4, 4);  check_f("pkt80 v0 y", f, 360.0f);
    memcpy(&f, out80 + 0x14 + 32, 4); check_f("pkt80 v1 x", f, 1280.0f);
    memcpy(&f, out80 + 0x14 + 36, 4); check_f("pkt80 v1 y", f, 720.0f);

    memset(pkt74, 0, sizeof(pkt74));
    pkt74[7] = 0x76u; /* 0x74 + semi-trans bit 0x02 */
    s16 = 100; memcpy(pkt74 + 8, &s16, 2);
    s16 = 200; memcpy(pkt74 + 10, &s16, 2);
    u16 = 50;  memcpy(pkt74 + 12, &u16, 2);
    u16 = 40;  memcpy(pkt74 + 14, &u16, 2);
    {
        uint32_t tid = 0x123u;
        uint32_t got_tid = 0u;
        memcpy(pkt74 + 16, &tid, 4);
        check_u("pkt74 size", ow_p3_d3d_packet_bytes(pkt74), 20u);
        /* 1:1 scale leaves kind 0x74 intact (20 bytes) */
        sz = ow_p3_scale_d3d_packet(pkt74, 20u, 640, 480, 640, 480, out74, sizeof(out74));
        check_u("pkt74 1:1 size", sz, 20u);
        check_u("pkt74 1:1 kind", out74[7], 0x76u);
        /* 640x480 -> 1280x720 promotes 0x74 -> 0x7C (24 bytes) preserving original UV rect */
        sz = ow_p3_scale_d3d_packet(pkt74, 20u, 640, 480, 1280, 720, out74, sizeof(out74));
        check_u("pkt74 promoted size", sz, 24u);
        check_u("pkt74 promoted kind", out74[7], 0x7Eu);
        memcpy(&s16, out74 + 8, 2);  check_i("pkt74 x0", s16, 200);
        memcpy(&s16, out74 + 10, 2); check_i("pkt74 y0", s16, 300);
        memcpy(&u16, out74 + 12, 2); check_u("pkt74 w", u16, 100u);
        memcpy(&u16, out74 + 14, 2); check_u("pkt74 h", u16, 60u);
        check_u("pkt74 uv u0", out74[16], 0u);
        check_u("pkt74 uv v0", out74[17], 0u);
        check_u("pkt74 uv u1", out74[18], 50u);
        check_u("pkt74 uv v1", out74[19], 40u);
        memcpy(&got_tid, out74 + 20, 4);
        check_u("pkt74 moved tex_id", got_tid, 0x123u);
    }

    memset(bad, 0, sizeof(bad));
    bad[7] = 0x55u;
    check_u("unknown pkt size", ow_p3_d3d_packet_bytes(bad), 0u);
}

static void test_sound_request_translation(void)
{
    uint8_t req[52];
    int32_t world_pos[3] = { 12000, -4800, 3600 };
    const int32_t *pos_ptr = world_pos;
    int32_t v;
    float sc = 1.75f;
    ow_p3_sound_packet out;

    memset(req, 0, sizeof(req));
    v = 0x42; memcpy(req + 0x00, &v, 4);
    v = 99;   memcpy(req + 0x04, &v, 4);
    v = -1;   memcpy(req + 0x08, &v, 4);
    v = 75;   memcpy(req + 0x0C, &v, 4);
    v = 3;    memcpy(req + 0x10, &v, 4);
    v = 5;    memcpy(req + 0x14, &v, 4); /* logical slot stamped by ow_sound_submit */
    v = 1000; memcpy(req + 0x18, &v, 4);
    v = 9000; memcpy(req + 0x1C, &v, 4);
    memcpy(req + 0x20, &sc, 4);
    memcpy(req + 0x28, &pos_ptr, sizeof(pos_ptr));
    req[0x30] = 0x21u;
    /* Deliberate junk in untouched upper bytes 0x31..0x33 */
    req[0x31] = 0xAAu;
    req[0x32] = 0xBBu;
    req[0x33] = 0xCCu;

    ow_p3_translate_sound_request(req, &out);
    check_i("snd id", out.bank_sfx_id, 0x42);
    check_i("snd key", out.key, 99);
    check_i("snd logical_ch from +0x14", out.logical_ch, 5);
    check_i("snd vol_pct", out.vol_pct, 75);
    check_i("snd min_dist", out.min_dist, 1000);
    check_i("snd max_dist", out.max_dist, 9000);
    check_f("snd scale", out.scale_f32, 1.75f);
    check_i("snd has_pos", out.has_pos, 1);
    check_i("snd pos[0]", out.pos[0], 12000);
    check_i("snd pos[1]", out.pos[1], -4800);
    check_i("snd pos[2]", out.pos[2], 3600);
    check_u("snd flags byte-only", out.flags, 0x21u);
}

static int32_t g_enum_seen = 0;
static char    g_enum_name[64];

static int32_t __stdcall test_enum_cb(const void *desc, uint32_t *timeout,
                                      uint32_t flags, void *ctx)
{
    const uint8_t *d = (const uint8_t *)desc;
    const char *nm = NULL;
    uint32_t ptr_u32 = 0u;
    (void)timeout; (void)flags; (void)ctx;
    memcpy(&ptr_u32, d + 0x30u, 4u);
    nm = (const char *)(uintptr_t)ptr_u32;
    g_enum_seen++;
    if (nm != NULL) {
        strncpy(g_enum_name, nm, sizeof(g_enum_name) - 1u);
        g_enum_name[sizeof(g_enum_name) - 1u] = '\0';
    }
    return 1;
}

static void test_dp3_com_vtable_and_lifecycle(void)
{
    ow_phase3_api api = make_mock_api();
    ow_p3_dp3_object dp;
    const ow_p3_dp3_vtbl *vt;
    uint8_t sdesc[0x50];
    uint8_t caps[0x28];
    uint8_t out_sdesc[256];
    uint32_t sz = 0u;
    uint32_t pid = 0u;
    uint32_t from = 0u, to = 0u;
    uint8_t rx_small[4];
    uint8_t rx_full[32];
    const char *sname = "VesperaHost";
    uint32_t sname_ptr = (uint32_t)(uintptr_t)sname;
    uint32_t u32;
    int32_t hr;

    /* 1. Verify exact 32-bit DirectPlay3A COM vtable byte offsets! */
    check_u("vtbl QueryInterface", (uint32_t)offsetof(ow_p3_dp3_vtbl, QueryInterface), 0x00u);
    check_u("vtbl AddRef",         (uint32_t)offsetof(ow_p3_dp3_vtbl, AddRef),         0x04u);
    check_u("vtbl Release",        (uint32_t)offsetof(ow_p3_dp3_vtbl, Release),        0x08u);
    check_u("vtbl Close",          (uint32_t)offsetof(ow_p3_dp3_vtbl, Close),          0x10u);
    check_u("vtbl CreatePlayer",   (uint32_t)offsetof(ow_p3_dp3_vtbl, CreatePlayer),   0x18u);
    check_u("vtbl DestroyPlayer",  (uint32_t)offsetof(ow_p3_dp3_vtbl, DestroyPlayer),  0x24u);
    check_u("vtbl EnumSessions",   (uint32_t)offsetof(ow_p3_dp3_vtbl, EnumSessions),   0x34u);
    check_u("vtbl GetCaps",        (uint32_t)offsetof(ow_p3_dp3_vtbl, GetCaps),        0x38u);
    check_u("vtbl GetSessionDesc", (uint32_t)offsetof(ow_p3_dp3_vtbl, GetSessionDesc), 0x58u);
    check_u("vtbl Initialize",     (uint32_t)offsetof(ow_p3_dp3_vtbl, Initialize),     0x5Cu);
    check_u("vtbl Open",           (uint32_t)offsetof(ow_p3_dp3_vtbl, Open),           0x60u);
    check_u("vtbl Receive",        (uint32_t)offsetof(ow_p3_dp3_vtbl, Receive),        0x64u);
    check_u("vtbl Send",           (uint32_t)offsetof(ow_p3_dp3_vtbl, Send),           0x68u);
    check_u("vtbl SetSessionDesc", (uint32_t)offsetof(ow_p3_dp3_vtbl, SetSessionDesc), 0x7Cu);

    memset(&g_mock, 0, sizeof(g_mock));
    ow_p3_dp3_init(&dp, &api);
    vt = dp.lpVtbl;

    check_i("dp3 Initialize", vt->Initialize(&dp, NULL), 0);

    memset(sdesc, 0, sizeof(sdesc));
    u32 = 0x50u; memcpy(sdesc + 0x00, &u32, 4);
    u32 = 0x12u; memcpy(sdesc + 0x04, &u32, 4);
    u32 = 6u;    memcpy(sdesc + 0x28, &u32, 4);
    memcpy(sdesc + 0x30, &sname_ptr, 4);
    u32 = 0x111u; memcpy(sdesc + 0x40, &u32, 4);
    u32 = 0x222u; memcpy(sdesc + 0x44, &u32, 4);
    check_i("dp3 Open CREATE", vt->Open(&dp, sdesc, 2u), 0);
    check_i("dp3 mock host called", g_mock.net_hosts, 1);

    memset(caps, 0, sizeof(caps));
    check_i("dp3 GetCaps", vt->GetCaps(&dp, caps, 0u), 0);
    memcpy(&u32, caps + 0x10, 4);
    check_u("dp3 caps max_players", u32, 8u);

    check_i("dp3 CreatePlayer", vt->CreatePlayer(&dp, &pid, NULL, NULL, NULL, 0u, 0u), 0);
    check_u("dp3 player id", pid, 42u);

    /* Two-step GetSessionDesc matching ow_net_join (mission.c:7606-7618) */
    sz = 0u;
    hr = vt->GetSessionDesc(&dp, NULL, &sz);
    check_i("dp3 GetSessionDesc size probe", hr, (int32_t)0x8877001Eu);
    check_i("dp3 GetSessionDesc needed > 0x50", (sz > 0x50u) ? 1 : 0, 1);
    check_i("dp3 GetSessionDesc fill", vt->GetSessionDesc(&dp, out_sdesc, &sz), 0);
    memcpy(&u32, out_sdesc + 0x30, 4);
    check_str("dp3 GetSessionDesc name", (const char *)(uintptr_t)u32, "VesperaHost");
    memcpy(&u32, out_sdesc + 0x40, 4);
    check_u("dp3 GetSessionDesc user1", u32, 0x111u);

    /* EnumSessions */
    g_enum_seen = 0;
    g_enum_name[0] = '\0';
    check_i("dp3 EnumSessions", vt->EnumSessions(&dp, sdesc, 100u, (void *)test_enum_cb, NULL, 0u), 0);
    check_i("dp3 EnumSessions count", g_enum_seen, 1);
    check_str("dp3 EnumSessions name", g_enum_name, "VesperaLAN");

    /* Send (guaranteed & unreliable) */
    check_i("dp3 Send guaranteed", vt->Send(&dp, 42u, 0u, 1u, (void *)"HELLO", 5u), 0);
    check_u("dp3 Send peer", g_mock.last_send_peer, 0u);
    check_u("dp3 Send len", g_mock.last_send_len, 5u);
    check_u("dp3 Send rel", g_mock.last_send_reliable, 1u);

    /* Receive: buffer too small -> retry succeeds -> empty returns NOMESSAGES */
    g_mock.rx_ready = 1;
    g_mock.rx_from  = 7u;
    g_mock.rx_len   = 9u;
    memcpy(g_mock.rx_payload, "OUTWARS98", 9u);
    sz = 4u;
    hr = vt->Receive(&dp, &from, &to, 0u, rx_small, &sz);
    check_i("dp3 Receive small buf", hr, (int32_t)0x8877001Eu);
    check_u("dp3 Receive needed len", sz, 9u);
    sz = sizeof(rx_full);
    hr = vt->Receive(&dp, &from, &to, 0u, rx_full, &sz);
    check_i("dp3 Receive retry ok", hr, 0);
    check_u("dp3 Receive from", from, 7u);
    check_u("dp3 Receive to", to, 42u);
    check_u("dp3 Receive len", sz, 9u);
    check_i("dp3 Receive payload", memcmp(rx_full, "OUTWARS98", 9u), 0);
    sz = sizeof(rx_full);
    hr = vt->Receive(&dp, &from, &to, 0u, rx_full, &sz);
    check_i("dp3 Receive empty", hr, (int32_t)0x887700BEu);

    check_i("dp3 DestroyPlayer", vt->DestroyPlayer(&dp, pid), 0);
    check_i("dp3 Close", vt->Close(&dp), 0);
    check_i("dp3 mock leave called", g_mock.net_leaves, 1);
    check_u("dp3 Release", vt->Release(&dp), 0u);
}

static void test_all_five_cut_points(void)
{
    ow_phase3_api api = make_mock_api();
    ow_phase3_config cfg;
    char resolved[256];
    ow_texture tex_tab[4];
    uint8_t dummy_px[16];
    uint16_t dummy_pal[256];
    uint8_t pkt80[0x14 + 3 * 32];
    uint16_t bb565[16];
    uint8_t fog_rgb[3] = { 100u, 110u, 120u };
    float sw_zero[3] = { 0.0f, 0.0f, 0.0f };
    uint8_t req52[52];
    int32_t off3[3] = { 10, 20, 30 };
    int32_t bas9[9] = { 4096,0,0, 0,4096,0, 0,0,4096 };
    uint8_t dik[256];
    uint32_t evs[40];
    uint32_t ev_cnt = 10u;
    uint8_t ptr7[7];
    uint8_t joy[104];

    memset(&g_mock, 0, sizeof(g_mock));
    memset(&cfg, 0, sizeof(cfg));
    cfg.struct_size  = (uint32_t)sizeof(cfg);
    cfg.renderer     = OW_REN_GL3;
    cfg.visual_mode  = OW_VMODE_ENHANCED;
    cfg.fog_mode     = OW_FOG_AUTO;
    cfg.filter_mode  = OW_FILTER_AUTO;
    cfg.dither_16bit = -1;
    cfg.fps_cap      = -1;
    cfg.msaa_samples = -1;
    cfg.wide_fov     = -1;
    cfg.hd_textures  = -1;
    cfg.input        = OW_INPUT_SDL3;
    cfg.audio        = OW_AUDIO_SDL3;
    cfg.net          = OW_NET_LOOPBACK;
    cfg.vfs          = OW_VFS_CASEFOLD;
    strcpy(cfg.game_dir, "C:\\GOG");

    check_i("attach mock", ow_p3_attach_mock_api_for_test(&api, &cfg, mock_log), 0);
    check_i("mock vfs active", ow_p3_vfs_active(), 1);
    check_i("mock ren active", ow_p3_ren_active(), 1);
    check_i("mock aud active", ow_p3_audio_active(), 1);
    check_i("mock inp active", ow_p3_input_active(), 1);
    check_i("mock net active", ow_p3_net_active(), 1);
    check_i("mock oc.gry loaded", g_mock.aud_banks, 1);

    /* 1. VFS */
    check_i("vfs rooted hit",
            ow_p3_vfs_resolve_path("c:/gog/MISN\\MIK01.MIS", resolved, sizeof(resolved)), 1);
    check_str("vfs resolved path", resolved, "C:\\GOG\\misn\\Mik01.mis");
    check_i("vfs outside root reject",
            ow_p3_vfs_resolve_path("C:\\Windows\\system32\\foo.dll", resolved, sizeof(resolved)), 0);

    /* 2. Renderer */
    memset(tex_tab, 0, sizeof(tex_tab));
    memset(dummy_px, 1, sizeof(dummy_px));
    memset(dummy_pal, 0x7F, sizeof(dummy_pal));
    tex_tab[0].pixels     = dummy_px;
    tex_tab[0].palette    = dummy_pal;
    tex_tab[0].width      = 4u;
    tex_tab[0].height     = 4u;
    tex_tab[0].pixel_mode = 0u;
    ow_p3_ren_mirror_tpc(tex_tab, 0, 1, 0);
    check_i("ren clear on append=0", g_mock.ren_clears, 1);
    check_i("ren tex upload #1", g_mock.ren_tex_uploads, 1);
    check_u("ren tex is565=0", g_mock.last_tex_is565, 0u);
    /* Duplicate slot call with unchanged signature should dedup */
    ow_p3_ren_mirror_slot(tex_tab, 0);
    check_i("ren tex dedup", g_mock.ren_tex_uploads, 1);
    /* Flipping pixel_mode to 9 (565) triggers re-upload */
    tex_tab[0].pixel_mode = 9u;
    ow_p3_ren_mirror_slot(tex_tab, 0);
    check_i("ren tex reupload on 565", g_mock.ren_tex_uploads, 2);
    check_u("ren tex is565=1", g_mock.last_tex_is565, 1u);

    ow_p3_ren_sync_atmosphere(1u, fog_rgb, 0.5f, 30000.0f, sw_zero);
    check_i("ren atmo set", g_mock.ren_atmo_sets, 1);
    check_f("ren atmo d3d_fog_end", g_mock.last_atmo.d3d_fog_end, 60000.0f);
    check_f("ren atmo sw synth", g_mock.last_atmo.sw_fog_factor[0], 1.0f);

    /* Frame 1: 3D packet clears 2D overlay and suppresses backbuffer overwrite */
    memset(pkt80, 0, sizeof(pkt80));
    pkt80[6] = 3u; pkt80[7] = 0x80u;
    ow_p3_ren_begin_scene();
    ow_p3_ren_submit_packet(pkt80, 640, 480);
    ow_p3_ren_mirror_backbuffer(bb565, 4, 4, 8, 1);
    ow_p3_ren_present();
    check_i("ren frame1 2d cleared", g_mock.ren_2d_clears, 1);
    check_i("ren frame1 backbuf suppressed", g_mock.ren_2d_uploads, 0);
    check_i("ren frame1 presented", g_mock.ren_presents, 1);

    /* Frame 2: Menu/SW frame (no 3D packets) mirrors backbuffer */
    ow_p3_ren_mirror_backbuffer(bb565, 4, 4, 8, 0);
    ow_p3_ren_present();
    check_i("ren frame2 backbuf uploaded", g_mock.ren_2d_uploads, 1);
    check_i("ren frame2 presented", g_mock.ren_presents, 2);

    /* 3. Audio */
    memset(req52, 0, sizeof(req52));
    ow_p3_audio_refresh_listener(off3, bas9, 65534);
    check_i("aud listener", g_mock.aud_listeners, 1);
    check_i("aud start", ow_p3_audio_send_packet(OW_P3_SND_START, req52), 1);
    (void)ow_p3_audio_send_packet(OW_P3_SND_UPDATE, req52);
    (void)ow_p3_audio_send_packet(OW_P3_SND_STOP, req52);
    ow_p3_audio_flush(-1);
    check_i("aud voice load", ow_p3_audio_voice_load("sfx\\v.wav", 1), 0);
    check_i("aud voice play", ow_p3_audio_voice_play(1), 0);
    ow_p3_audio_voice_stop();
    ow_p3_audio_voice_free(0);
    check_i("aud voice done", ow_p3_audio_voice_is_done(), 1);
    check_i("aud cd", ow_p3_audio_cd_command(5u, 0), 0);
    {
        uint8_t cd_obj[0x28];
        uint32_t open_flag = 0u;
        uint32_t from_tmsf = 0x00020107u; /* track 7 in low byte */
        memset(cd_obj, 0, sizeof(cd_obj));
        check_i("aud cd_obj open", ow_p3_audio_cd_command_obj(cd_obj, 0u), 0);
        memcpy(&open_flag, cd_obj + 0x24u, 4);
        check_u("aud cd_obj open_flag=1", open_flag, 1u);
        memcpy(cd_obj + 0x10u, &from_tmsf, 4);
        check_i("aud cd_obj play_track", ow_p3_audio_cd_command_obj(cd_obj, 1u), 0);
        check_u("aud cd_obj play_track cmd", g_mock.last_cd_cmd, 1u);
        check_i("aud cd_obj play_track arg", g_mock.last_cd_arg, 7);
        check_i("aud cd_obj play_range", ow_p3_audio_cd_command_obj(cd_obj, 2u), 0);
        check_u("aud cd_obj play_range cmd", g_mock.last_cd_cmd, 2u);
        check_i("aud cd_obj play_range arg", g_mock.last_cd_arg, 7);
        check_i("aud cd_obj close", ow_p3_audio_cd_command_obj(cd_obj, 8u), 0);
        memcpy(&open_flag, cd_obj + 0x24u, 4);
        check_u("aud cd_obj open_flag=0", open_flag, 0u);
    }
    check_i("aud starts", g_mock.aud_starts, 1);
    check_i("aud updates", g_mock.aud_updates, 1);
    check_i("aud stops", g_mock.aud_stops, 1);
    check_i("aud flushes", g_mock.aud_flushes, 1);

    /* 4. Input */
    check_i("inp dik", ow_p3_input_read_dik_state(dik), 0);
    check_u("inp DIK_W", dik[0x11], 0x80u);
    check_i("inp pumps after dik", g_mock.inp_pumps, 1);
    check_i("inp events", ow_p3_input_read_dik_events(evs, &ev_cnt), 0);
    check_i("inp pumps after events", g_mock.inp_pumps, 2);
    check_u("inp ev_cnt", ev_cnt, 1u);
    check_u("inp ev0 scan", evs[0], 0x39u);
    check_u("inp ev0 pressed", evs[1], 0x80u);
    memset(ptr7, 0, sizeof(ptr7));
    ow_p3_input_sample_pointer(ptr7);
    check_u("inp ptr -x", ptr7[1], 12u);
    check_u("inp ptr +y", ptr7[2], 7u);
    check_u("inp ptr btnL", ptr7[4], 1u);
    check_u("inp ptr btnR", ptr7[5], 0u);
    check_u("inp ptr btnM", ptr7[6], 1u);
    memset(joy, 0, sizeof(joy));
    ow_p3_input_sample_gamepad(joy);
    check_u("inp pad btn0", joy[1], 1u);
    check_u("inp pad btn1", joy[2], 0u);
    check_u("inp pad btn2", joy[3], 1u);
    check_u("inp pad axis0", joy[33], 200u);
    check_u("inp pad axis3", joy[36], 128u);
    check_u("inp pad pov9000", joy[48], 1u);

    /* 5. Net singleton COM pointer */
    check_i("net dp3 non-null", (ow_p3_net_get_dp3() != NULL) ? 1 : 0, 1);

    /* Clean non-terminating shutdown calls api->shutdown() */
    ow_p3_shutdown(0);
    check_i("clean shutdown called", g_mock.shutdown_calls, 1);
}

int main(void)
{
    test_legacy_default();
    test_env_opt_in_no_dllmain_load();
    test_packet_scaling();
    test_sound_request_translation();
    test_dp3_com_vtable_and_lifecycle();
    test_all_five_cut_points();

    if (g_failures != 0) {
        fprintf(stderr, "test_phase3_bridge: %d failure(s)\n", g_failures);
        return 1;
    }
    printf("test_phase3_bridge: all checks passed\n");
    return 0;
}
