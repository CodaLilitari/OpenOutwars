#ifndef OW_NET_LAN_SIGNAL_H
#define OW_NET_LAN_SIGNAL_H

/* OpenOutwars Phase 3 Milestone 3D:
 *   - Serverless UDP LAN discovery beacon (default port 27915, configurable)
 *   - Embedded non-blocking micro-HTTP JSON signaling server & client
 *       GET  /info
 *       POST /offer            (SDP offer + ICE candidates -> SDP answer + candidates)
 *       GET  /mission/<name>   (sandboxed .MIS serving)
 *
 * Compatible with direct-IP / LAN play (zero external server) AND any future
 * external HTTP signaling lobby speaking the same /info & /offer JSON schema.
 */

#include "net/ow_net_transport.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OW_SIGNAL_MAX_SDP_LEN        16384u
#define OW_SIGNAL_MAX_CANDIDATES     32u
#define OW_SIGNAL_MAX_CANDIDATE_LEN  512u

typedef struct ow_signal_offer_req {
    char     guid[OW_NET_GUID_STR_CAP];
    char     callsign[OW_NET_NAME_CAP];
    char     password[OW_NET_NAME_CAP];
    char     sdp[OW_SIGNAL_MAX_SDP_LEN];
    char     candidates[OW_SIGNAL_MAX_CANDIDATES][OW_SIGNAL_MAX_CANDIDATE_LEN];
    uint32_t candidate_count;
} ow_signal_offer_req;

typedef struct ow_signal_offer_resp {
    uint32_t            peer_id;
    uint32_t            host_peer_id;
    char                sdp[OW_SIGNAL_MAX_SDP_LEN];
    char                candidates[OW_SIGNAL_MAX_CANDIDATES][OW_SIGNAL_MAX_CANDIDATE_LEN];
    uint32_t            candidate_count;
    ow_net_session_desc session;
} ow_signal_offer_resp;

/* Host callback invoked by embedded HTTP server upon POST /offer.
 * Return OW_NET_OK to answer 200 OK, OW_NET_ERR_AUTH -> 403,
 * OW_NET_ERR_FULL -> 503, OW_NET_ERR_INVALID -> 400. */
typedef int (*ow_lan_signal_offer_cb)(void *ctx,
                                      const ow_signal_offer_req *req,
                                      ow_signal_offer_resp *resp);

/* Optional override callback for GET /mission/<name> (used e.g. by tests to serve
 * synthetic/corrupt/oversized payloads without modifying game directories).
 * Return OW_NET_OK and fill *out_data and *out_len (caller frees *out_data via free())
 * to override disk lookup, or OW_NET_ERR_NOT_FOUND to fall through to serve_missions_dir. */
typedef int (*ow_lan_signal_mission_cb)(void *ctx,
                                        const char *raw_name,
                                        uint8_t **out_data,
                                        size_t *out_len);

typedef struct ow_lan_signal_server_cfg {
    const char              *bind_addr;          /* NULL / "" -> 0.0.0.0 */
    uint16_t                 lan_port;           /* UDP port (0 = ephemeral when ephemeral_lan_port!=0, else 27915) */
    uint16_t                 http_port;          /* TCP port (0 = OS ephemeral) */
    int                      ephemeral_lan_port;
    int                      disable_lan_beacon;
    const char              *serve_missions_dir; /* Optional read-only dir for GET /mission/<name>.mis */
    ow_lan_signal_offer_cb   on_offer;
    void                    *offer_ctx;
    ow_lan_signal_mission_cb on_mission;
    void                    *mission_ctx;
} ow_lan_signal_server_cfg;

typedef struct ow_lan_signal_server ow_lan_signal_server;

/* Lifecycle */
int  ow_lan_signal_server_create(ow_lan_signal_server **out_srv,
                                 const ow_lan_signal_server_cfg *cfg,
                                 const ow_net_session_desc *initial_session);
void ow_lan_signal_server_destroy(ow_lan_signal_server *srv);

/* Update live session metadata advertised by UDP beacon & GET /info. */
void ow_lan_signal_server_set_session(ow_lan_signal_server *srv,
                                      const ow_net_session_desc *session);

/* Query actual bound ports (useful when ephemeral ports = 0 were requested). */
uint16_t ow_lan_signal_server_http_port(const ow_lan_signal_server *srv);
uint16_t ow_lan_signal_server_lan_port(const ow_lan_signal_server *srv);

/* Pump non-blocking UDP + TCP signaling I/O once (waits up to wait_ms). */
int  ow_lan_signal_server_poll(ow_lan_signal_server *srv, uint32_t wait_ms);

/* Optional background pump thread so single-threaded callers can host & join in-process. */
int  ow_lan_signal_server_start_bg(ow_lan_signal_server *srv);
void ow_lan_signal_server_stop_bg(ow_lan_signal_server *srv);

/* ---------------------------------------------------------------------------
 * Client Discovery & Micro-HTTP JSON Signaling Operations
 * --------------------------------------------------------------------------- */

/* Send UDP LAN probe on `lan_port` (to `target_host`, or broadcast + 127.0.0.1 if NULL)
 * and collect matching Outwars session announcements within `timeout_ms`. */
int ow_lan_signal_discover(uint16_t lan_port,
                           const char *target_host,
                           uint32_t timeout_ms,
                           ow_net_session_desc *out_list,
                           uint32_t max_items,
                           uint32_t *out_count);

/* Parse "host:port", "http://host:port", or "http://host:port/prefix". */
int ow_lan_signal_parse_endpoint(const char *endpoint,
                                 uint16_t default_port,
                                 char *out_host, size_t host_cap,
                                 uint16_t *out_port,
                                 char *out_base_path, size_t path_cap);

/* GET <endpoint>/info -> populates out_desc. */
int ow_lan_signal_http_get_info(const char *endpoint,
                                uint32_t timeout_ms,
                                ow_net_session_desc *out_desc);

/* POST <endpoint>/offer -> exchanges SDP offer/candidates for SDP answer/candidates. */
int ow_lan_signal_http_post_offer(const char *endpoint,
                                  uint32_t timeout_ms,
                                  const ow_signal_offer_req *req,
                                  ow_signal_offer_resp *out_resp);

#ifdef __cplusplus
}
#endif

#endif /* OW_NET_LAN_SIGNAL_H */
