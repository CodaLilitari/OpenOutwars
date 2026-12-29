/* OpenOutwars Phase 4: Browser WebRTC DataChannel Transport (Emscripten JS/WASM).
 *
 * Implements ow_net_create_webrtc() speaking the EXACT wire & HTTP signaling
 * protocol as desktop src/net/ow_net_webrtc.cpp (libdatachannel) & ow-lobby:
 *   - Dual WebRTC DataChannels:
 *       "ow-rel"   -> ordered: true
 *       "ow-unrel" -> ordered: false, maxRetransmits: 0
 *   - 12-byte binary frame header:
 *       [0]    kind (1=DATA, 2=PEER_JOIN, 3=PEER_LEAVE, 4=SESSION, 5=GOODBYE)
 *       [1]    reliable (0/1)
 *       [2..3] reserved (0)
 *       [4..7] le32 src_peer_id
 *       [8..11] le32 dst_peer_id
 *       [12..] payload bytes
 *   - HTTP JSON signaling:
 *       POST <endpoint>/offer { guid, callsign, password, sdp, candidates[] }
 *       -> { peer_id, host_peer_id, sdp, candidates[], name, mission, ... }
 */

#include "net/ow_net_transport.h"

#include <emscripten/emscripten.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Nothing of what has come may get lost, also not while the page is hidden and nobody reads it. Eight players
 * send some 200 messages a second, so this is a few minutes of them. Whoever is further behind is out. */
#define OW_WASM_NET_QCAP 65536u

typedef struct wasm_net_evt_slot {
    uint32_t type;
    uint32_t peer_id;
    uint32_t reliable;
    uint32_t data_len;
    uint8_t *data;
    char     peer_name[OW_NET_NAME_CAP];
} wasm_net_evt_slot;

typedef struct wasm_webrtc_impl {
    int                 initialized;
    int                 connecting;
    int                 connected;
    uint32_t            local_peer_id;
    char                callsign[OW_NET_NAME_CAP];
    char                ice_servers[512];
    ow_net_session_desc session;

    wasm_net_evt_slot  *queue; /* a ring */
    uint32_t            q_cap, q_head, q_count;
    uint32_t            q_read; /* so many from its head on have been given away, and are free with the next poll */
} wasm_webrtc_impl;

static wasm_webrtc_impl *g_active_wasm_rtc = NULL;

static void copy_str(char *dst, size_t cap, const char *src)
{
    size_t len;
    if (dst == NULL || cap == 0u) return;
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }
    len = strlen(src);
    if (len >= cap) len = cap - 1u;
    if (len > 0u) memcpy(dst, src, len);
    dst[len] = '\0';
}

static uint32_t rd_le32(const uint8_t *p)
{
    return ((uint32_t)p[0]) |
           ((uint32_t)p[1] << 8u) |
           ((uint32_t)p[2] << 16u) |
           ((uint32_t)p[3] << 24u);
}

static void wr_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8u) & 0xFFu);
    p[2] = (uint8_t)((v >> 16u) & 0xFFu);
    p[3] = (uint8_t)((v >> 24u) & 0xFFu);
}

static void clear_queue(wasm_webrtc_impl *w)
{
    uint32_t i;
    for (i = 0u; i < w->q_count; i++) free(w->queue[(w->q_head + i) % w->q_cap].data);
    w->q_head = w->q_count = w->q_read = 0u;
}

/* Returns 0 when there is no room for one more. */
static int queue_grows(wasm_webrtc_impl *w)
{
    const uint32_t cap = w->q_cap != 0u ? 2u * w->q_cap : 256u;
    wasm_net_evt_slot *more;
    uint32_t i;
    if (w->q_count < w->q_cap) return 1;
    if (cap > OW_WASM_NET_QCAP) return 0;
    more = (wasm_net_evt_slot *)calloc(cap, sizeof(*more));
    if (more == NULL) return 0;
    for (i = 0u; i < w->q_count; i++) more[i] = w->queue[(w->q_head + i) % w->q_cap];
    free(w->queue);
    w->queue  = more;
    w->q_cap  = cap;
    w->q_head = 0u;
    return 1;
}

static void push_evt(wasm_webrtc_impl *w, uint32_t type, uint32_t peer_id,
                     uint32_t reliable, const uint8_t *data, uint32_t len,
                     const char *name)
{
    wasm_net_evt_slot *slot;
    if (w == NULL) return;
    if (!queue_grows(w)) {
        /* With a part missing the rest is no use. */
        clear_queue(w);
        w->connected = w->connecting = 0;
        type         = OW_NET_EVT_DISCONNECTED;
        data         = NULL;
        len          = 0u;
        if (!queue_grows(w)) return;
    }
    slot = &w->queue[(w->q_head + w->q_count) % w->q_cap];
    memset(slot, 0, sizeof(*slot));
    slot->type     = type;
    slot->peer_id  = peer_id;
    slot->reliable = reliable;
    slot->data_len = len;
    copy_str(slot->peer_name, sizeof(slot->peer_name), name);
    if (data != NULL && len > 0u) {
        slot->data = (uint8_t *)malloc(len);
        if (slot->data != NULL) {
            memcpy(slot->data, data, len);
        } else {
            slot->data_len = 0u;
        }
    }
    w->q_count++;
}

/* Callbacks invoked from browser JS RTCPeerConnection / RTCDataChannel handlers */
EMSCRIPTEN_KEEPALIVE
void ow_wasm_webrtc_on_connected(uint32_t assigned_peer_id, const char *session_name,
                                 const char *mission_name)
{
    wasm_webrtc_impl *w = g_active_wasm_rtc;
    if (w == NULL) return;
    w->connecting    = 0;
    w->connected     = 1;
    w->local_peer_id = (assigned_peer_id != 0u) ? assigned_peer_id : 2u;
    if (session_name != NULL) copy_str(w->session.name, sizeof(w->session.name), session_name);
    if (mission_name != NULL) copy_str(w->session.mission, sizeof(w->session.mission), mission_name);
    push_evt(w, OW_NET_EVT_PEER_JOIN, OW_NET_PEER_HOST, 1u, NULL, 0u, "Host");
}

EMSCRIPTEN_KEEPALIVE
void ow_wasm_webrtc_on_disconnected(void)
{
    wasm_webrtc_impl *w = g_active_wasm_rtc;
    if (w == NULL) return;
    if (w->connected || w->connecting) {
        w->connected     = 0;
        w->connecting    = 0;
        w->local_peer_id = OW_NET_PEER_NONE;
        push_evt(w, OW_NET_EVT_DISCONNECTED, OW_NET_PEER_HOST, 1u, NULL, 0u, "");
    }
}

EMSCRIPTEN_KEEPALIVE
void ow_wasm_webrtc_on_frame(const uint8_t *frame, uint32_t len, int reliable)
{
    wasm_webrtc_impl *w = g_active_wasm_rtc;
    uint8_t kind;
    uint32_t src_peer;
    if (w == NULL || frame == NULL || len < 12u) return;
    kind     = frame[0];
    src_peer = rd_le32(frame + 4u);
    if (kind == 1u) {
        push_evt(w, OW_NET_EVT_DATA, src_peer, reliable ? 1u : 0u,
                 frame + 12u, len - 12u, "");
    } else if (kind == 2u) {
        char cname[OW_NET_NAME_CAP];
        uint32_t n = (len - 12u < sizeof(cname) - 1u) ? (len - 12u) : (uint32_t)(sizeof(cname) - 1u);
        memcpy(cname, frame + 12u, n);
        cname[n] = '\0';
        push_evt(w, OW_NET_EVT_PEER_JOIN, src_peer, 1u, NULL, 0u, cname);
    } else if (kind == 3u) {
        push_evt(w, OW_NET_EVT_PEER_LEAVE, src_peer, 1u, NULL, 0u, "");
    } else if (kind == 5u) {
        ow_wasm_webrtc_on_disconnected();
    }
}

/* Browser-side WebRTC DataChannel engine via EM_JS (gracefully no-ops in Node.js) */
EM_JS(int, ow_js_webrtc_join, (const char *endpoint_ptr, const char *callsign_ptr,
                               const char *password_ptr, const char *ice_ptr), {
    if (typeof RTCPeerConnection === "undefined" || typeof fetch === "undefined") {
        return -3; /* OW_NET_ERR_UNSUPPORTED in headless Node.js */
    }
    let endpoint = UTF8ToString(endpoint_ptr);
    while (endpoint.endsWith("/")) {
        endpoint = endpoint.slice(0, -1);
    }
    const callsign = UTF8ToString(callsign_ptr);
    const password = UTF8ToString(password_ptr);
    const iceCsv   = UTF8ToString(ice_ptr);
    const iceServers = [];
    if (iceCsv) {
        const parts = iceCsv.split(new RegExp("[,;]"));
        for (const tok of parts) {
            const u = tok.trim();
            if (u) iceServers.push({ urls: u });
        }
    }
    if (Module._owRtc && Module._owRtc.pc) {
        try { Module._owRtc.pc.close(); } catch (e) {}
    }
    const pc = new RTCPeerConnection({ iceServers });
    const state = {
        pc,
        rel: null,
        unrel: null,
        relOpen: false,
        unrelOpen: false,
        answer: null,
        notifiedConnected: false,
        candidates: []
    };
    Module._owRtc = state;

    function maybeNotifyConnected() {
        if (!state.relOpen || !state.unrelOpen || !state.answer || state.notifiedConnected) {
            return;
        }
        state.notifiedConnected = true;
        const ans = state.answer;
        const sName = ans.name || "WebRTC Game";
        const mName = ans.mission || "";
        const sPtr = stringToNewUTF8(sName);
        const mPtr = stringToNewUTF8(mName);
        _ow_wasm_webrtc_on_connected(ans.peer_id || 2, sPtr, mPtr);
        _free(sPtr);
        _free(mPtr);
    }

    function wireChannel(dc, reliable) {
        dc.binaryType = "arraybuffer";
        dc.onopen = () => {
            if (reliable) state.relOpen = true;
            else state.unrelOpen = true;
            maybeNotifyConnected();
        };
        dc.onmessage = (ev) => {
            const bytes = new Uint8Array(ev.data);
            const ptr = _malloc(bytes.length);
            if (!ptr) return;
            HEAPU8.set(bytes, ptr);
            _ow_wasm_webrtc_on_frame(ptr, bytes.length, reliable ? 1 : 0);
            _free(ptr);
        };
        dc.onclose = () => { _ow_wasm_webrtc_on_disconnected(); };
        dc.onerror = () => { _ow_wasm_webrtc_on_disconnected(); };
    }

    state.rel   = pc.createDataChannel("ow-rel", { ordered: true });
    state.unrel = pc.createDataChannel("ow-unrel", { ordered: false, maxRetransmits: 0 });
    wireChannel(state.rel, true);
    wireChannel(state.unrel, false);

    pc.onicecandidate = (ev) => {
        if (ev.candidate && ev.candidate.candidate) {
            state.candidates.push(ev.candidate.candidate);
        }
    };
    pc.onconnectionstatechange = () => {
        /* "disconnected" can still become better by itself, and is "failed" otherwise. */
        if (pc.connectionState === "failed" || pc.connectionState === "closed") {
            _ow_wasm_webrtc_on_disconnected();
        }
    };

    const hasProto = endpoint.startsWith("http://") || endpoint.startsWith("https://");
    const url = hasProto ? (endpoint + "/offer") : ("http://" + endpoint + "/offer");
    (async () => {
        try {
            const offer = await pc.createOffer();
            await pc.setLocalDescription(offer);
            await new Promise((resolve) => {
                if (pc.iceGatheringState === "complete") return resolve();
                const timer = setTimeout(resolve, 2500);
                pc.addEventListener("icegatheringstatechange", () => {
                    if (pc.iceGatheringState === "complete") {
                        clearTimeout(timer);
                        resolve();
                    }
                });
            });
            const resp = await fetch(url, {
                method: "POST",
                headers: { "Content-Type": "application/json" },
                body: JSON.stringify({
                    guid: "{AC660000-8AF9-11D0-A8BC-00A0C9008A48}",
                    callsign,
                    password,
                    sdp: pc.localDescription ? pc.localDescription.sdp : offer.sdp,
                    candidates: state.candidates
                })
            });
            if (!resp.ok) {
                _ow_wasm_webrtc_on_disconnected();
                return;
            }
            const ans = await resp.json();
            await pc.setRemoteDescription({ type: "answer", sdp: ans.sdp });
            if (Array.isArray(ans.candidates)) {
                for (const c of ans.candidates) {
                    const raw = String(c || "").trim();
                    const cand = raw.startsWith("a=") ? raw.slice(2) : raw;
                    if (cand) {
                        try { await pc.addIceCandidate({ candidate: cand, sdpMid: "0" }); } catch (e) {}
                    }
                }
            }
            state.answer = ans;
            maybeNotifyConnected();
        } catch (err) {
            console.error("[ow-webrtc-wasm] join error:", err);
            _ow_wasm_webrtc_on_disconnected();
        }
    })();
    return 0;
});

EM_JS(int, ow_js_webrtc_send, (const uint8_t *frame_ptr, uint32_t len, int reliable), {
    const st = Module._owRtc;
    if (!st) return -2;
    const dc = reliable ? st.rel : st.unrel;
    if (!dc || dc.readyState !== "open") return -2;
    const slice = HEAPU8.slice(frame_ptr, frame_ptr + len);
    dc.send(slice);
    return 0;
});

EM_JS(void, ow_js_webrtc_close, (void), {
    const st = Module._owRtc;
    if (!st) return;
    try { if (st.rel) st.rel.close(); } catch (e) {}
    try { if (st.unrel) st.unrel.close(); } catch (e) {}
    try { if (st.pc) st.pc.close(); } catch (e) {}
    Module._owRtc = null;
});

/* ---------------------------------------------------------------------------
 * ow_net_transport Vtable Implementation
 * --------------------------------------------------------------------------- */

static int w_init(ow_net_transport *self, const ow_net_config *cfg)
{
    wasm_webrtc_impl *w = (wasm_webrtc_impl *)self->impl;
    if (w == NULL) return OW_NET_ERR_INVALID;
    ow_net_session_desc_defaults(&w->session);
    copy_str(w->callsign, sizeof(w->callsign),
             (cfg != NULL && cfg->local_callsign != NULL) ? cfg->local_callsign : "Pilot");
    if (cfg != NULL && cfg->ice_servers != NULL) {
        copy_str(w->ice_servers, sizeof(w->ice_servers), cfg->ice_servers);
    }
    w->initialized   = 1;
    g_active_wasm_rtc = w;
    return OW_NET_OK;
}

static void w_leave(ow_net_transport *self)
{
    wasm_webrtc_impl *w = (wasm_webrtc_impl *)self->impl;
    if (w == NULL) return;
    if (w->connected) {
        uint8_t bye[12];
        memset(bye, 0, sizeof(bye));
        bye[0] = 5u; /* GOODBYE */
        bye[1] = 1u;
        wr_le32(bye + 4u, w->local_peer_id);
        wr_le32(bye + 8u, OW_NET_PEER_HOST);
        (void)ow_js_webrtc_send(bye, 12u, 1);
    }
    ow_js_webrtc_close();
    w->connecting    = 0;
    w->connected     = 0;
    w->local_peer_id = OW_NET_PEER_NONE;
    clear_queue(w);
}

static void w_shutdown(ow_net_transport *self)
{
    wasm_webrtc_impl *w = (wasm_webrtc_impl *)self->impl;
    if (w == NULL) return;
    w_leave(self);
    w->initialized = 0;
    if (g_active_wasm_rtc == w) {
        g_active_wasm_rtc = NULL;
    }
}

static int w_host(ow_net_transport *self, const ow_net_session_desc *desc)
{
    /* Browser clients join desktop or Dropzone-lobby hosts via POST /offer. */
    (void)self;
    (void)desc;
    return OW_NET_ERR_UNSUPPORTED;
}

static int w_discover(ow_net_transport *self, ow_net_session_desc *out_list,
                      uint32_t max_items, uint32_t *out_count, uint32_t timeout_ms)
{
    (void)self; (void)out_list; (void)max_items; (void)timeout_ms;
    if (out_count != NULL) *out_count = 0u;
    return OW_NET_OK;
}

static int w_join(ow_net_transport *self, const char *addr_or_session,
                  const ow_net_session_desc *desc)
{
    wasm_webrtc_impl *w = (wasm_webrtc_impl *)self->impl;
    const char *pwd = (desc != NULL) ? desc->password : "";
    int rc;
    if (w == NULL || !w->initialized || addr_or_session == NULL || addr_or_session[0] == '\0') {
        return OW_NET_ERR_INVALID;
    }
    w->connected     = 0;
    w->local_peer_id = OW_NET_PEER_NONE;
    w->connecting    = 1;
    copy_str(w->session.host_addr, sizeof(w->session.host_addr), addr_or_session);
    rc = ow_js_webrtc_join(addr_or_session, w->callsign, pwd, w->ice_servers);
    if (rc != 0) {
        w->connecting = 0;
    }
    return rc;
}

static int w_send(ow_net_transport *self, uint32_t peer_id,
                  const void *bytes, uint32_t len, int reliable)
{
    wasm_webrtc_impl *w = (wasm_webrtc_impl *)self->impl;
    uint8_t *frame;
    int rc;

    if (w == NULL || !w->connected || len > OW_NET_MAX_PACKET_BYTES) {
        return OW_NET_ERR_STATE;
    }
    frame = (uint8_t *)malloc(12u + (size_t)len);
    if (frame == NULL) return OW_NET_ERR_NOMEM;
    frame[0] = 1u; /* kFrameData */
    frame[1] = reliable ? 1u : 0u;
    frame[2] = 0u;
    frame[3] = 0u;
    wr_le32(frame + 4u, w->local_peer_id);
    wr_le32(frame + 8u, peer_id);
    if (len > 0u && bytes != NULL) {
        memcpy(frame + 12u, bytes, len);
    }
    rc = ow_js_webrtc_send(frame, 12u + len, reliable ? 1 : 0);
    free(frame);
    return rc;
}

static uint32_t w_poll(ow_net_transport *self, ow_net_event *out_events, uint32_t max_events)
{
    wasm_webrtc_impl *w = (wasm_webrtc_impl *)self->impl;
    uint32_t out_n = 0u;

    if (w == NULL || out_events == NULL || max_events == 0u) return 0u;
    for (; w->q_read > 0u; w->q_read--) {
        free(w->queue[w->q_head].data);
        w->queue[w->q_head].data = NULL;
        w->q_head = (w->q_head + 1u) % w->q_cap;
        w->q_count--;
    }

    while (out_n < w->q_count && out_n < max_events) {
        const wasm_net_evt_slot *s = &w->queue[(w->q_head + out_n) % w->q_cap];
        ow_net_event *ev = &out_events[out_n++];
        memset(ev, 0, sizeof(*ev));
        ev->type     = s->type;
        ev->peer_id  = s->peer_id;
        ev->reliable = s->reliable;
        ev->data_len = s->data_len;
        ev->data     = s->data;
        copy_str(ev->peer_name, sizeof(ev->peer_name), s->peer_name);
    }
    w->q_read = out_n;
    return out_n;
}

static uint32_t w_local_peer_id(const ow_net_transport *self)
{
    const wasm_webrtc_impl *w = (const wasm_webrtc_impl *)self->impl;
    return (w != NULL && w->connected) ? w->local_peer_id : OW_NET_PEER_NONE;
}

static int w_get_session_desc(const ow_net_transport *self, ow_net_session_desc *out_desc)
{
    const wasm_webrtc_impl *w = (const wasm_webrtc_impl *)self->impl;
    if (w == NULL || out_desc == NULL) return OW_NET_ERR_INVALID;
    *out_desc = w->session;
    return OW_NET_OK;
}

static int w_set_session_desc(ow_net_transport *self, const ow_net_session_desc *desc)
{
    wasm_webrtc_impl *w = (wasm_webrtc_impl *)self->impl;
    if (w == NULL || desc == NULL) return OW_NET_ERR_INVALID;
    w->session = *desc;
    return OW_NET_OK;
}

static int w_download_mission(ow_net_transport *self, const char *url_or_name,
                              const char *dest_name, char *out_saved_path, size_t out_cap)
{
    (void)self; (void)url_or_name; (void)dest_name; (void)out_saved_path; (void)out_cap;
    return OW_NET_ERR_UNSUPPORTED;
}

static void w_destroy(ow_net_transport *self)
{
    if (self == NULL) return;
    w_shutdown(self);
    if (self->impl != NULL) free(((wasm_webrtc_impl *)self->impl)->queue);
    free(self->impl);
    free(self);
}

static const ow_net_transport_vtbl k_wasm_webrtc_vtbl = {
    "webrtc-wasm",
    w_init,
    w_shutdown,
    w_host,
    w_discover,
    w_join,
    w_leave,
    w_send,
    w_poll,
    w_local_peer_id,
    w_get_session_desc,
    w_set_session_desc,
    w_download_mission,
    w_destroy
};

ow_net_transport *ow_net_create_webrtc(void)
{
    ow_net_transport *t = (ow_net_transport *)calloc(1u, sizeof(ow_net_transport));
    wasm_webrtc_impl *w = (wasm_webrtc_impl *)calloc(1u, sizeof(wasm_webrtc_impl));
    if (t == NULL || w == NULL) {
        free(t);
        free(w);
        return NULL;
    }
    t->vtbl = &k_wasm_webrtc_vtbl;
    t->impl = w;
    return t;
}
