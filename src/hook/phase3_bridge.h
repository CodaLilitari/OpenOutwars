#ifndef OW_HOOK_PHASE3_BRIDGE_H
#define OW_HOOK_PHASE3_BRIDGE_H

/* 32-bit Watcom Phase 2 <-> Phase 3 opt-in runtime bridge.
 *
 * Strictly zero-impact when no Phase 3 environment variable requests a
 * non-legacy backend: LoadLibraryA("ow_phase3.dll") is NEVER called and
 * every ow_p3_*_active() probe returns 0 immediately.
 *
 * When opted in via OW_RENDERER / OW_AUDIO / OW_INPUT / OW_NET / OW_VFS,
 * DllMain ONLY parses environment variables (no LoadLibraryA under the
 * Windows loader lock). On the first post-DllMain cut-point, the bridge
 * loads ow_phase3.dll, binds ow_phase3_get_api(OW_PHASE3_ABI_VERSION),
 * initializes enabled subsystems, and logs [p3] telemetry via ow_log.
 */

#include "owhook.h"
#include "../phase3/ow_phase3_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*ow_p3_log_fn)(const char *line);

/* Audio packet verb enum (keeps raw outwars.exe text VAs out of phase3_bridge.c). */
#define OW_P3_SND_START  1
#define OW_P3_SND_UPDATE 2
#define OW_P3_SND_STOP   3

/* ---------------------------------------------------------------------------
 * Lifecycle & env opt-in probe (safe inside DllMain: no LoadLibraryA!)
 * --------------------------------------------------------------------------- */

void ow_p3_probe_env(ow_p3_log_fn log_fn, const char *exe_dir);
void ow_p3_probe_env_custom(ow_p3_log_fn log_fn, const char *exe_dir,
                            ow_phase3_getenv_fn getenv_cb, void *ctx);
void ow_p3_shutdown(int32_t process_terminating);

/* Fast opt-in queries (0 when legacy default; lazy-load triggers on ensure). */
int32_t ow_p3_any_wanted(void);
int32_t ow_p3_vfs_active(void);
int32_t ow_p3_ren_active(void);
int32_t ow_p3_audio_active(void);
int32_t ow_p3_input_active(void);
int32_t ow_p3_net_active(void);

/* Explicit post-DllMain lazy load trigger (idempotent). Returns 1 if loaded. */
int32_t ow_p3_ensure_loaded(void);

/* Test / diagnostics helpers */
void ow_p3_reset_for_test(void);
int32_t ow_p3_attach_mock_api_for_test(const ow_phase3_api *api,
                                       const ow_phase3_config *cfg,
                                       ow_p3_log_fn log_fn);
const ow_phase3_config *ow_p3_get_config(void);
const ow_visual_switches *ow_p3_get_visual_switches(void);
uint32_t ow_p3_get_dll_load_attempts(void);

/* ---------------------------------------------------------------------------
 * Cut-Point 1: VFS (OW_VFS=casefold)
 * --------------------------------------------------------------------------- */

/* Resolves an incoming Outwars path (relative or rooted under game_dir) via
 * p3->vfs.resolve. Returns 1 and writes resolved OS path if found, else 0. */
int32_t ow_p3_vfs_resolve_path(const char *path, char *out_os_path,
                               uint32_t out_cap);

/* ---------------------------------------------------------------------------
 * Cut-Point 2: Renderer (OW_RENDERER=gl3|sdl3gpu)
 * --------------------------------------------------------------------------- */

/* Pure packet sizing & viewport scaling helper (unit-tested). Returns scaled
 * packet byte length (>0) on success, 0 for unknown/unsupported packet kinds. */
uint32_t ow_p3_d3d_packet_bytes(const uint8_t *packet);
uint32_t ow_p3_scale_d3d_packet(const uint8_t *packet, uint32_t packet_bytes,
                                int32_t src_w, int32_t src_h,
                                int32_t dst_w, int32_t dst_h,
                                uint8_t *out_buf, uint32_t out_cap);

void ow_p3_ren_mirror_tpc(const ow_texture *table, int32_t first_slot,
                          int32_t count, int32_t append);
void ow_p3_ren_mirror_slot(const ow_texture *table, int32_t slot);
void ow_p3_ren_sync_atmosphere(uint32_t fog_enabled, const uint8_t fog_rgb[3],
                               float fog_mean, float fog_range,
                               const float sw_factors[3]);
void ow_p3_ren_begin_scene(void);
void ow_p3_ren_submit_packet(const uint8_t *packet,
                             int32_t game_w, int32_t game_h);
void ow_p3_ren_mirror_backbuffer(const uint16_t *pixels, int32_t w, int32_t h,
                                 int32_t pitch_bytes, int32_t d3d_flag);
void ow_p3_ren_present(void);

/* ---------------------------------------------------------------------------
 * Cut-Point 3: Audio (OW_AUDIO=sdl3)
 * --------------------------------------------------------------------------- */

/* Pure 52-byte sound request (0xFA265C) -> ow_p3_sound_packet translator. */
void ow_p3_translate_sound_request(const uint8_t *req52,
                                   ow_p3_sound_packet *out_pkt);

int32_t ow_p3_audio_send_packet(int32_t op, const uint8_t *req52);
void    ow_p3_audio_flush(int32_t channel);
void    ow_p3_audio_refresh_listener(const int32_t offset[3],
                                     const int32_t basis[9],
                                     int32_t master_vol);
void    ow_p3_audio_refresh_slots(uint8_t active_20[20],
                                  int32_t *out_available);
int32_t ow_p3_audio_load_bank(uint32_t bank_slot, const char *rel_path);
int32_t ow_p3_audio_voice_load(const char *rel_path, int32_t slot_id);
int32_t ow_p3_audio_voice_play(int32_t slot_id);
void    ow_p3_audio_voice_stop(void);
void    ow_p3_audio_voice_free(int32_t slot_index);
int32_t ow_p3_audio_voice_is_done(void);
int32_t ow_p3_audio_cd_command(uint32_t cmd, int32_t track_or_arg);
int32_t ow_p3_audio_cd_command_obj(uint8_t *cd_obj, uint32_t cmd);

/* ---------------------------------------------------------------------------
 * Cut-Point 4: Input (OW_INPUT=sdl3)
 * --------------------------------------------------------------------------- */

int32_t ow_p3_input_read_dik_state(uint8_t out_keys[256]);
int32_t ow_p3_input_read_dik_events(uint32_t *out_events_4dw,
                                    uint32_t *in_out_count);
void    ow_p3_input_sample_pointer(uint8_t values_7b[7]);
void    ow_p3_input_sample_gamepad(uint8_t *joy_out);

/* ---------------------------------------------------------------------------
 * Cut-Point 5: Networking (OW_NET=none|loopback|dplay|webrtc)
 * 32-bit C IDirectPlay3A COM vtable backed by ow_p3_net_api.
 * --------------------------------------------------------------------------- */

typedef struct ow_p3_dp3_vtbl {
    int32_t (__stdcall *QueryInterface)(void *self, const void *riid, void **ppv);       /* +0x00 (0)  */
    uint32_t(__stdcall *AddRef)(void *self);                                             /* +0x04 (1)  */
    uint32_t(__stdcall *Release)(void *self);                                            /* +0x08 (2)  */
    int32_t (__stdcall *AddPlayerToGroup)(void *self, uint32_t g, uint32_t p);           /* +0x0C (3)  */
    int32_t (__stdcall *Close)(void *self);                                              /* +0x10 (4)  */
    int32_t (__stdcall *CreateGroup)(void *self, void *a, void *b, void *c, uint32_t d, uint32_t e); /* +0x14 (5) */
    int32_t (__stdcall *CreatePlayer)(void *self, uint32_t *out_id, void *name, void *evt,
                                      void *data, uint32_t data_len, uint32_t flags);    /* +0x18 (6)  */
    int32_t (__stdcall *DeletePlayerFromGroup)(void *self, uint32_t g, uint32_t p);      /* +0x1C (7)  */
    int32_t (__stdcall *DestroyGroup)(void *self, uint32_t g);                           /* +0x20 (8)  */
    int32_t (__stdcall *DestroyPlayer)(void *self, uint32_t p);                          /* +0x24 (9)  */
    int32_t (__stdcall *EnumGroupPlayers)(void *self, uint32_t a, void *b, void *c, void *d, uint32_t e); /* +0x28 (10) */
    int32_t (__stdcall *EnumGroups)(void *self, void *a, void *b, void *c, uint32_t d);  /* +0x2C (11) */
    int32_t (__stdcall *EnumPlayers)(void *self, void *a, void *b, void *c, uint32_t d); /* +0x30 (12) */
    int32_t (__stdcall *EnumSessions)(void *self, void *desc, uint32_t timeout,
                                      void *cb, void *ctx, uint32_t flags);              /* +0x34 (13) */
    int32_t (__stdcall *GetCaps)(void *self, void *caps, uint32_t flags);                /* +0x38 (14) */
    int32_t (__stdcall *GetGroupData)(void *self, uint32_t a, void *b, void *c, uint32_t d); /* +0x3C (15) */
    int32_t (__stdcall *GetGroupName)(void *self, uint32_t a, void *b, void *c);         /* +0x40 (16) */
    int32_t (__stdcall *GetMessageCount)(void *self, uint32_t a, uint32_t *out_cnt);     /* +0x44 (17) */
    int32_t (__stdcall *GetPlayerAddress)(void *self, uint32_t a, void *b, void *c);     /* +0x48 (18) */
    int32_t (__stdcall *GetPlayerCaps)(void *self, uint32_t a, void *b, uint32_t c);     /* +0x4C (19) */
    int32_t (__stdcall *GetPlayerData)(void *self, uint32_t a, void *b, void *c, uint32_t d); /* +0x50 (20) */
    int32_t (__stdcall *GetPlayerName)(void *self, uint32_t a, void *b, void *c);        /* +0x54 (21) */
    int32_t (__stdcall *GetSessionDesc)(void *self, void *buf, uint32_t *in_out_size);   /* +0x58 (22) */
    int32_t (__stdcall *Initialize)(void *self, void *guid);                             /* +0x5C (23) */
    int32_t (__stdcall *Open)(void *self, void *desc, uint32_t flags);                   /* +0x60 (24) */
    int32_t (__stdcall *Receive)(void *self, uint32_t *from_id, uint32_t *to_id,
                                 uint32_t flags, void *data, uint32_t *in_out_size);     /* +0x64 (25) */
    int32_t (__stdcall *Send)(void *self, uint32_t from_id, uint32_t to_id,
                              uint32_t flags, void *data, uint32_t data_size);           /* +0x68 (26) */
    int32_t (__stdcall *SetGroupData)(void *self, uint32_t a, void *b, uint32_t c, uint32_t d); /* +0x6C (27) */
    int32_t (__stdcall *SetGroupName)(void *self, uint32_t a, void *b, uint32_t c);      /* +0x70 (28) */
    int32_t (__stdcall *SetPlayerData)(void *self, uint32_t a, void *b, uint32_t c, uint32_t d); /* +0x74 (29) */
    int32_t (__stdcall *SetPlayerName)(void *self, uint32_t a, void *b, uint32_t c);     /* +0x78 (30) */
    int32_t (__stdcall *SetSessionDesc)(void *self, void *desc, uint32_t flags);         /* +0x7C (31) */
} ow_p3_dp3_vtbl;

typedef struct ow_p3_dp3_object {
    const ow_p3_dp3_vtbl *lpVtbl;
    uint32_t              refcount;
    const ow_phase3_api  *api;
    uint32_t              local_player_id;
    uint32_t              session_flags;
    uint32_t              max_players;
    uint32_t              cur_players;
    uint32_t              user_fields[4];
    uint8_t               guid_instance[16];
    uint8_t               guid_application[16];
    char                  session_name[64];
    char                  password[64];
    char                  host_addr[128];
    /* Saved oversized Receive payload so a buffer-size probe retry succeeds. */
    int32_t               has_pending_rx;
    uint32_t              pending_from;
    uint32_t              pending_len;
    uint8_t               pending_buf[2048];
} ow_p3_dp3_object;

/* Initialize a caller-owned IDirectPlay3A COM bridge object (for tests) or
 * obtain the singleton COM bridge backed by the live Phase 3 DLL. */
void  ow_p3_dp3_init(ow_p3_dp3_object *obj, const ow_phase3_api *api);
void *ow_p3_net_get_dp3(void);

#ifdef __cplusplus
}
#endif

#endif /* OW_HOOK_PHASE3_BRIDGE_H */
