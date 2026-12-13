#ifndef OW_NET_TRANSPORT_H
#define OW_NET_TRANSPORT_H

/* OpenOutwars Phase 3 Milestone 3D: Layered Networking Transport Interface.
 *
 * Pure C11 contract shared across all backends:
 *   - none         (src/net/ow_net_none.c)         : offline stub, zero sockets
 *   - loopback     (src/net/ow_net_loopback.c)     : in-process 2..8 peer star router
 *   - dplay        (src/net/ow_net_dplay_bridge.c) : DirectPlay 5/3A wire-compatible bridge
 *   - webrtc       (src/net/ow_net_webrtc.cpp)     : libdatachannel WebRTC star transport
 */

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---------------------------------------------------------------------------
 * Constants & Outwars Application GUID
 * --------------------------------------------------------------------------- */

/* Outwars retail (0x526734) and trial (0x5274C0) DirectPlay application GUID. */
#define OW_OUTWARS_APP_GUID_STR "{AC660000-8AF9-11D0-A8BC-00A0C9008A48}"

#define OW_NET_MAX_PEERS            8u
#define OW_NET_PEER_NONE            0u
#define OW_NET_PEER_HOST            1u
#define OW_NET_PEER_BROADCAST       0xFFFFFFFFu

#define OW_NET_DEFAULT_LAN_PORT     27915u
#define OW_NET_DEFAULT_SIGNAL_PORT  27916u
#define OW_NET_MAX_PACKET_BYTES     65536u
#define OW_NET_MAX_MIS_BYTES        (256u * 1024u)

#define OW_NET_NAME_CAP             64u
#define OW_NET_ADDR_CAP             128u
#define OW_NET_GUID_STR_CAP         40u

/* ---------------------------------------------------------------------------
 * Return codes (0 = OK, negative = error)
 * --------------------------------------------------------------------------- */

typedef enum ow_net_result {
    OW_NET_OK              =   0,
    OW_NET_ERR_INVALID     =  -1,
    OW_NET_ERR_STATE       =  -2,
    OW_NET_ERR_UNSUPPORTED =  -3,
    OW_NET_ERR_NOMEM       =  -4,
    OW_NET_ERR_FULL        =  -5,
    OW_NET_ERR_NOT_FOUND   =  -6,
    OW_NET_ERR_AUTH        =  -7,
    OW_NET_ERR_IO          =  -8,
    OW_NET_ERR_TIMEOUT     =  -9,
    OW_NET_ERR_SECURITY    = -10,
    OW_NET_ERR_CLOSED      = -11
} ow_net_result;

/* ---------------------------------------------------------------------------
 * Event & Peer flags
 * --------------------------------------------------------------------------- */

typedef enum ow_net_event_type {
    OW_NET_EVT_NONE            = 0,
    OW_NET_EVT_PEER_JOIN       = 1,
    OW_NET_EVT_PEER_LEAVE      = 2,
    OW_NET_EVT_DATA            = 3,
    OW_NET_EVT_DISCONNECTED    = 4,
    OW_NET_EVT_SESSION_UPDATED = 5
} ow_net_event_type;

enum {
    OW_NET_PEER_FLAG_CONNECTED = 1u << 0,
    OW_NET_PEER_FLAG_HOST      = 1u << 1,
    OW_NET_PEER_FLAG_LOCAL     = 1u << 2
};

/* ---------------------------------------------------------------------------
 * POD Structs
 * --------------------------------------------------------------------------- */

/* Binary layout matches Win32 GUID (16 bytes). */
typedef struct ow_net_guid {
    uint32_t data1;
    uint16_t data2;
    uint16_t data3;
    uint8_t  data4[8];
} ow_net_guid;

#define OW_OUTWARS_APP_GUID_INIT \
    { 0xAC660000u, 0x8AF9u, 0x11D0u, \
      { 0xA8u, 0xBCu, 0x00u, 0xA0u, 0xC9u, 0x00u, 0x8Au, 0x48u } }

typedef struct ow_net_peer_info {
    uint32_t peer_id;
    uint32_t flags;
    char     callsign[OW_NET_NAME_CAP];
    uint32_t rtt_ms;
} ow_net_peer_info;

typedef struct ow_net_session_desc {
    ow_net_guid app_guid;
    ow_net_guid instance_guid;
    char        name[OW_NET_NAME_CAP];
    char        mission[OW_NET_NAME_CAP];
    char        password[OW_NET_NAME_CAP];
    char        host_addr[OW_NET_ADDR_CAP];
    uint32_t    max_players;   /* 1..OW_NET_MAX_PEERS (0 -> default 8) */
    uint32_t    cur_players;
    uint32_t    flags;
    uint32_t    user1;         /* DirectPlay DPSESSIONDESC2 dwUser1..dwUser4 */
    uint32_t    user2;
    uint32_t    user3;
    uint32_t    user4;
    uint16_t    signal_port;   /* HTTP signaling port (0 = ephemeral/default) */
    uint16_t    lan_port;      /* UDP LAN beacon port (0 = default/ephemeral) */
} ow_net_session_desc;

typedef struct ow_net_event {
    uint32_t       type;       /* ow_net_event_type */
    uint32_t       peer_id;
    uint32_t       reliable;   /* 1 = reliable, 0 = unreliable */
    uint32_t       data_len;
    const uint8_t *data;       /* valid until next poll(), leave(), or shutdown() */
    char           peer_name[OW_NET_NAME_CAP];
} ow_net_event;

typedef struct ow_net_config {
    const char *local_callsign;
    const char *signal_url;          /* NULL/"lan" for serverless LAN/direct-IP, or external http:// URL */
    const char *ice_servers;         /* Comma/semicolon separated STUN/TURN URLs (OW_ICE_SERVERS) */
    const char *custom_missions_dir; /* Sandboxed writable directory for downloaded .MIS files */
    const char *serve_missions_dir;  /* Optional read-only dir host serves under GET /mission/<name>.mis */
    uint16_t    lan_port;            /* UDP LAN discovery port (0 = OW_NET_DEFAULT_LAN_PORT unless ephemeral_lan_port!=0) */
    uint16_t    signal_port;         /* TCP HTTP signaling port (0 = OS ephemeral port) */
    int         ephemeral_lan_port;  /* Non-zero: bind UDP LAN socket to port 0 (OS ephemeral) */
    int         disable_lan_beacon;  /* Non-zero: do not open UDP LAN beacon socket */
    void       *backend_ctx;         /* Backend-specific context (e.g. ow_net_loopback_hub*) */
} ow_net_config;

/* ---------------------------------------------------------------------------
 * Layered Transport Vtable
 * --------------------------------------------------------------------------- */

typedef struct ow_net_transport ow_net_transport;

typedef struct ow_net_transport_vtbl {
    const char *name;

    int      (*init)(ow_net_transport *self, const ow_net_config *cfg);
    void     (*shutdown)(ow_net_transport *self);

    int      (*host)(ow_net_transport *self, const ow_net_session_desc *desc);
    int      (*discover)(ow_net_transport *self, ow_net_session_desc *out_list,
                         uint32_t max_items, uint32_t *out_count, uint32_t timeout_ms);
    int      (*join)(ow_net_transport *self, const char *addr_or_session,
                     const ow_net_session_desc *desc);
    void     (*leave)(ow_net_transport *self);

    int      (*send)(ow_net_transport *self, uint32_t peer_id,
                     const void *bytes, uint32_t len, int reliable);
    uint32_t (*poll)(ow_net_transport *self, ow_net_event *out_events, uint32_t max_events);

    uint32_t (*local_peer_id)(const ow_net_transport *self);
    int      (*get_session_desc)(const ow_net_transport *self, ow_net_session_desc *out_desc);
    int      (*set_session_desc)(ow_net_transport *self, const ow_net_session_desc *desc);

    int      (*download_mission)(ow_net_transport *self, const char *url_or_name,
                                 const char *dest_name, char *out_saved_path, size_t out_cap);

    void     (*destroy)(ow_net_transport *self);
} ow_net_transport_vtbl;

struct ow_net_transport {
    const ow_net_transport_vtbl *vtbl;
    void                        *impl;
};

/* ---------------------------------------------------------------------------
 * Common GUID & Session Helpers (implemented in ow_net_none.c)
 * --------------------------------------------------------------------------- */

ow_net_guid ow_net_guid_outwars(void);
int         ow_net_guid_is_zero(const ow_net_guid *g);
int         ow_net_guid_equal(const ow_net_guid *a, const ow_net_guid *b);
int         ow_net_guid_format(const ow_net_guid *g, char *out_buf, size_t out_cap);
int         ow_net_guid_parse(const char *str, ow_net_guid *out_g);

void        ow_net_session_desc_defaults(ow_net_session_desc *desc);
void        ow_net_config_defaults(ow_net_config *cfg);

/* Safe dispatch helpers over the vtable. */
int      ow_net_init(ow_net_transport *t, const ow_net_config *cfg);
void     ow_net_shutdown(ow_net_transport *t);
int      ow_net_host(ow_net_transport *t, const ow_net_session_desc *desc);
int      ow_net_discover(ow_net_transport *t, ow_net_session_desc *out_list,
                         uint32_t max_items, uint32_t *out_count, uint32_t timeout_ms);
int      ow_net_join(ow_net_transport *t, const char *addr_or_session,
                     const ow_net_session_desc *desc);
void     ow_net_leave(ow_net_transport *t);
int      ow_net_send(ow_net_transport *t, uint32_t peer_id,
                     const void *bytes, uint32_t len, int reliable);
uint32_t ow_net_poll(ow_net_transport *t, ow_net_event *out_events, uint32_t max_events);
uint32_t ow_net_local_peer_id(const ow_net_transport *t);
int      ow_net_get_session_desc(const ow_net_transport *t, ow_net_session_desc *out_desc);
int      ow_net_set_session_desc(ow_net_transport *t, const ow_net_session_desc *desc);
int      ow_net_download_mission(ow_net_transport *t, const char *url_or_name,
                                 const char *dest_name, char *out_saved_path, size_t out_cap);
void     ow_net_destroy(ow_net_transport *t);

/* ---------------------------------------------------------------------------
 * Backend Factories
 * --------------------------------------------------------------------------- */

ow_net_transport *ow_net_create_none(void);
ow_net_transport *ow_net_create_loopback(void);
ow_net_transport *ow_net_create_dplay_bridge(void);
ow_net_transport *ow_net_create_webrtc(void);

/* ---------------------------------------------------------------------------
 * Loopback Hub Simulation Controls (implemented in ow_net_loopback.c)
 * --------------------------------------------------------------------------- */

typedef struct ow_net_loopback_hub ow_net_loopback_hub;

ow_net_loopback_hub *ow_net_loopback_hub_create(void);
void                 ow_net_loopback_hub_destroy(ow_net_loopback_hub *hub);
void                 ow_net_loopback_hub_set_sim(ow_net_loopback_hub *hub,
                                                 uint32_t latency_ms,
                                                 uint32_t unrel_drop_pct,
                                                 uint32_t rng_seed);
void                 ow_net_loopback_hub_advance_ms(ow_net_loopback_hub *hub,
                                                    uint32_t delta_ms);
uint64_t             ow_net_loopback_hub_now_ms(const ow_net_loopback_hub *hub);

/* ---------------------------------------------------------------------------
 * DirectPlay Wire Contract Adapter (implemented in ow_net_dplay_bridge.c)
 * Mirrors DPSESSIONDESC2 (0x50 bytes on 32-bit x86, outwars.exe 0x4DAA9F).
 * --------------------------------------------------------------------------- */

typedef struct ow_dp_wire_session_desc {
    uint32_t    dw_size;           /* 0x50 for 32-bit DPSESSIONDESC2 */
    uint32_t    dw_flags;
    ow_net_guid guid_instance;
    ow_net_guid guid_application;
    uint32_t    dw_max_players;
    uint32_t    dw_current_players;
    char        session_name[OW_NET_NAME_CAP];
    char        password[OW_NET_NAME_CAP];
    uint32_t    dw_reserved1;
    uint32_t    dw_reserved2;
    uint32_t    dw_user1;
    uint32_t    dw_user2;
    uint32_t    dw_user3;
    uint32_t    dw_user4;
} ow_dp_wire_session_desc;

int ow_net_dplay_is_supported(void);
int ow_net_dplay_validate_app_guid(const ow_net_guid *guid);
int ow_net_dplay_pack_session_desc(const ow_net_session_desc *in_desc,
                                   ow_dp_wire_session_desc *out_wire);
int ow_net_dplay_unpack_session_desc(const ow_dp_wire_session_desc *in_wire,
                                     ow_net_session_desc *out_desc);
uint32_t ow_net_dplay_send_flags(int reliable);

#ifdef __cplusplus
}
#endif

#endif /* OW_NET_TRANSPORT_H */
