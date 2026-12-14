#include "net/ow_net_transport.h"
#include "net/ow_net_http.h"
#include "net/ow_net_lan_signal.h"

#include <cstdlib>
#include <cstring>

#if defined(OW_HAVE_WEBRTC) && OW_HAVE_WEBRTC

#include <rtc/rtc.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr uint8_t kFrameData          = 1u;
constexpr uint8_t kFrameCtrlPeerJoin  = 2u;
constexpr uint8_t kFrameCtrlPeerLeave = 3u;
constexpr uint8_t kFrameCtrlSession   = 4u;
constexpr uint8_t kFrameCtrlGoodbye   = 5u;
constexpr size_t  kFrameHeaderBytes   = 12u;

std::atomic<int> g_webrtc_active_instances{0};
std::once_flag   g_webrtc_logger_once;

void copy_cstr(char *dst, size_t cap, const char *src)
{
    if (dst == nullptr || cap == 0u) {
        return;
    }
    if (src == nullptr) {
        dst[0] = '\0';
        return;
    }
    size_t len = std::strlen(src);
    if (len >= cap) {
        len = cap - 1u;
    }
    if (len > 0u) {
        std::memcpy(dst, src, len);
    }
    dst[len] = '\0';
}

void write_le32(uint8_t *dst, uint32_t v)
{
    dst[0] = static_cast<uint8_t>(v & 0xFFu);
    dst[1] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
    dst[2] = static_cast<uint8_t>((v >> 16u) & 0xFFu);
    dst[3] = static_cast<uint8_t>((v >> 24u) & 0xFFu);
}

uint32_t read_le32(const uint8_t *src)
{
    return static_cast<uint32_t>(src[0]) |
           (static_cast<uint32_t>(src[1]) << 8u) |
           (static_cast<uint32_t>(src[2]) << 16u) |
           (static_cast<uint32_t>(src[3]) << 24u);
}

rtc::binary make_frame(uint8_t kind, bool reliable, uint32_t src_peer,
                       uint32_t dst_peer, const void *payload, size_t len)
{
    rtc::binary out(kFrameHeaderBytes + len);
    auto *raw = reinterpret_cast<uint8_t *>(out.data());
    raw[0] = kind;
    raw[1] = reliable ? 1u : 0u;
    raw[2] = 0u;
    raw[3] = 0u;
    write_le32(raw + 4, src_peer);
    write_le32(raw + 8, dst_peer);
    if (len > 0u && payload != nullptr) {
        std::memcpy(raw + kFrameHeaderBytes, payload, len);
    }
    return out;
}

rtc::Configuration build_rtc_config(const std::string &ice_servers_csv)
{
    rtc::Configuration cfg;
    cfg.disableAutoNegotiation = true;
    /* Mandatory DTLS certificate fingerprint verification (never disable encryption). */
    cfg.disableFingerprintVerification = false;

    size_t start = 0u;
    while (start < ice_servers_csv.size()) {
        size_t sep = ice_servers_csv.find_first_of(",;", start);
        size_t end = (sep == std::string::npos) ? ice_servers_csv.size() : sep;
        std::string tok = ice_servers_csv.substr(start, end - start);
        while (!tok.empty() && (tok.front() == ' ' || tok.front() == '\t' ||
                                tok.front() == '\r' || tok.front() == '\n')) {
            tok.erase(tok.begin());
        }
        while (!tok.empty() && (tok.back() == ' ' || tok.back() == '\t' ||
                                tok.back() == '\r' || tok.back() == '\n')) {
            tok.pop_back();
        }
        if (!tok.empty()) {
            try {
                cfg.iceServers.emplace_back(tok);
            } catch (...) {
                /* Ignore malformed ICE URL rather than throwing across C boundary. */
            }
        }
        if (sep == std::string::npos) {
            break;
        }
        start = sep + 1u;
    }
    return cfg;
}

struct QueuedEvent {
    uint32_t             type = OW_NET_EVT_NONE;
    uint32_t             peer_id = OW_NET_PEER_NONE;
    uint32_t             reliable = 1u;
    std::vector<uint8_t> data;
    std::string          peer_name;
};

struct PeerSlot {
    uint32_t                          peer_id = OW_NET_PEER_NONE;
    std::string                       callsign;
    std::shared_ptr<rtc::PeerConnection> pc;
    std::shared_ptr<rtc::DataChannel>    rel_dc;
    std::shared_ptr<rtc::DataChannel>    unrel_dc;
    bool                              ready = false;
    bool                              closed = false;

    void close_quietly()
    {
        if (rel_dc) {
            rel_dc->resetCallbacks();
            try { rel_dc->close(); } catch (...) {}
            rel_dc.reset();
        }
        if (unrel_dc) {
            unrel_dc->resetCallbacks();
            try { unrel_dc->close(); } catch (...) {}
            unrel_dc.reset();
        }
        if (pc) {
            pc->resetCallbacks();
            try { pc->close(); } catch (...) {}
            pc.reset();
        }
        closed = true;
        ready  = false;
    }
};

struct WebRtcCore : public std::enable_shared_from_this<WebRtcCore> {
    std::mutex mutex;
    std::condition_variable cv;

    bool initialized = false;
    bool in_session  = false;
    bool is_host     = false;
    uint32_t local_peer_id = OW_NET_PEER_NONE;
    uint32_t next_peer_id  = 2u;

    std::string local_callsign = "Pilot";
    std::string signal_url     = "lan";
    std::string ice_servers;
    std::string custom_missions_dir;
    std::string serve_missions_dir;
    std::string connected_endpoint;
    uint16_t    lan_port           = OW_NET_DEFAULT_LAN_PORT;
    uint16_t    signal_port        = OW_NET_DEFAULT_SIGNAL_PORT;
    bool        ephemeral_lan_port = false;
    bool        disable_lan_beacon = false;

    ow_net_session_desc   session{};
    ow_lan_signal_server *signal_srv = nullptr;

    /* Host holds peer_id -> PeerSlot; Client holds single host_slot */
    std::map<uint32_t, std::shared_ptr<PeerSlot>> host_peers;
    std::shared_ptr<PeerSlot>                     client_host_slot;

    std::deque<QueuedEvent>          event_queue;
    std::vector<std::vector<uint8_t>> poll_hold;

    void enqueue_locked(uint32_t type, uint32_t peer_id, uint32_t reliable,
                        const uint8_t *data, size_t len, const std::string &name)
    {
        QueuedEvent ev;
        ev.type      = type;
        ev.peer_id   = peer_id;
        ev.reliable  = reliable;
        ev.peer_name = name;
        if (data != nullptr && len > 0u) {
            ev.data.assign(data, data + len);
        }
        event_queue.push_back(std::move(ev));
    }

    static bool send_on_slot(const std::shared_ptr<PeerSlot> &slot,
                             const rtc::binary &frame, bool reliable)
    {
        if (!slot || slot->closed) {
            return false;
        }
        auto dc = reliable ? slot->rel_dc : slot->unrel_dc;
        if (!dc || !dc->isOpen()) {
            return false;
        }
        try {
            (void)dc->send(frame);
            return true;
        } catch (...) {
            return false;
        }
    }

    void host_refresh_session_locked()
    {
        uint32_t count = 1u;
        for (const auto &kv : host_peers) {
            if (kv.second && !kv.second->closed && kv.second->ready) {
                count++;
            }
        }
        session.cur_players = count;
        if (signal_srv != nullptr) {
            ow_lan_signal_server_set_session(signal_srv, &session);
        }
    }

    void host_check_peer_ready(uint32_t peer_id)
    {
        std::vector<std::pair<std::shared_ptr<PeerSlot>, rtc::binary>> to_send;
        {
            std::lock_guard<std::mutex> lk(mutex);
            auto it = host_peers.find(peer_id);
            if (it == host_peers.end() || !it->second || it->second->closed || it->second->ready) {
                return;
            }
            auto &slot = it->second;
            if (!slot->rel_dc || !slot->unrel_dc ||
                !slot->rel_dc->isOpen() || !slot->unrel_dc->isOpen()) {
                return;
            }
            slot->ready = true;
            host_refresh_session_locked();
            enqueue_locked(OW_NET_EVT_PEER_JOIN, peer_id, 1u, nullptr, 0u, slot->callsign);

            /* Announce new peer to other ready guests, and existing guests to new peer. */
            rtc::binary join_new = make_frame(kFrameCtrlPeerJoin, true, peer_id,
                                              OW_NET_PEER_BROADCAST,
                                              slot->callsign.data(), slot->callsign.size());
            for (const auto &kv : host_peers) {
                if (kv.first == peer_id || !kv.second || kv.second->closed || !kv.second->ready) {
                    continue;
                }
                to_send.emplace_back(kv.second, join_new);
                rtc::binary join_existing = make_frame(kFrameCtrlPeerJoin, true, kv.first,
                                                       peer_id,
                                                       kv.second->callsign.data(),
                                                       kv.second->callsign.size());
                to_send.emplace_back(slot, std::move(join_existing));
            }
        }
        for (const auto &item : to_send) {
            (void)send_on_slot(item.first, item.second, true);
        }
    }

    void host_mark_peer_gone(uint32_t peer_id)
    {
        std::shared_ptr<PeerSlot> removed;
        std::vector<std::shared_ptr<PeerSlot>> notify_peers;
        std::string name;
        bool was_ready = false;

        {
            std::lock_guard<std::mutex> lk(mutex);
            auto it = host_peers.find(peer_id);
            if (it == host_peers.end()) {
                return;
            }
            removed = it->second;
            host_peers.erase(it);
            if (removed) {
                was_ready = removed->ready;
                name      = removed->callsign;
                removed->closed = true;
                removed->ready  = false;
            }
            if (was_ready) {
                host_refresh_session_locked();
                enqueue_locked(OW_NET_EVT_PEER_LEAVE, peer_id, 1u, nullptr, 0u, name);
                for (const auto &kv : host_peers) {
                    if (kv.second && !kv.second->closed && kv.second->ready) {
                        notify_peers.push_back(kv.second);
                    }
                }
            }
        }

        if (was_ready) {
            rtc::binary leave_frame = make_frame(kFrameCtrlPeerLeave, true, peer_id,
                                                 OW_NET_PEER_BROADCAST,
                                                 name.data(), name.size());
            for (const auto &p : notify_peers) {
                (void)send_on_slot(p, leave_frame, true);
            }
        }
        if (removed) {
            removed->close_quietly();
        }
    }

    void handle_incoming_frame(uint32_t from_slot_peer_id, bool via_reliable,
                               const uint8_t *raw, size_t raw_len)
    {
        if (raw == nullptr || raw_len < kFrameHeaderBytes) {
            return;
        }
        uint8_t  kind     = raw[0];
        bool     reliable = (raw[1] != 0u) && via_reliable;
        uint32_t src_peer = read_le32(raw + 4);
        uint32_t dst_peer = read_le32(raw + 8);
        const uint8_t *payload     = raw + kFrameHeaderBytes;
        size_t         payload_len = raw_len - kFrameHeaderBytes;

        if (is_host) {
            /* Enforce authenticated source peer ID on star hub. */
            src_peer = from_slot_peer_id;
            if (kind == kFrameCtrlGoodbye) {
                host_mark_peer_gone(from_slot_peer_id);
                return;
            }
            if (kind != kFrameData) {
                return;
            }

            std::vector<std::shared_ptr<PeerSlot>> relay_targets;
            {
                std::lock_guard<std::mutex> lk(mutex);
                std::string sender_name;
                auto sit = host_peers.find(src_peer);
                if (sit != host_peers.end() && sit->second) {
                    sender_name = sit->second->callsign;
                }
                if (dst_peer == OW_NET_PEER_HOST || dst_peer == OW_NET_PEER_BROADCAST) {
                    enqueue_locked(OW_NET_EVT_DATA, src_peer, reliable ? 1u : 0u,
                                   payload, payload_len, sender_name);
                }
                if (dst_peer == OW_NET_PEER_BROADCAST) {
                    for (const auto &kv : host_peers) {
                        if (kv.first != src_peer && kv.second &&
                            !kv.second->closed && kv.second->ready) {
                            relay_targets.push_back(kv.second);
                        }
                    }
                } else if (dst_peer != OW_NET_PEER_HOST && dst_peer != src_peer) {
                    auto dit = host_peers.find(dst_peer);
                    if (dit != host_peers.end() && dit->second &&
                        !dit->second->closed && dit->second->ready) {
                        relay_targets.push_back(dit->second);
                    }
                }
            }
            if (!relay_targets.empty()) {
                rtc::binary relay_frame = make_frame(kFrameData, reliable, src_peer, dst_peer,
                                                     payload, payload_len);
                for (const auto &t : relay_targets) {
                    (void)send_on_slot(t, relay_frame, reliable);
                }
            }
            return;
        }

        /* Client side */
        if (kind == kFrameData) {
            std::lock_guard<std::mutex> lk(mutex);
            enqueue_locked(OW_NET_EVT_DATA, src_peer, reliable ? 1u : 0u,
                           payload, payload_len, "");
        } else if (kind == kFrameCtrlPeerJoin) {
            std::string name(reinterpret_cast<const char *>(payload), payload_len);
            std::lock_guard<std::mutex> lk(mutex);
            enqueue_locked(OW_NET_EVT_PEER_JOIN, src_peer, 1u, nullptr, 0u, name);
        } else if (kind == kFrameCtrlPeerLeave) {
            std::string name(reinterpret_cast<const char *>(payload), payload_len);
            std::lock_guard<std::mutex> lk(mutex);
            enqueue_locked(OW_NET_EVT_PEER_LEAVE, src_peer, 1u, nullptr, 0u, name);
        } else if (kind == kFrameCtrlSession) {
            if (payload_len == sizeof(ow_net_session_desc)) {
                std::lock_guard<std::mutex> lk(mutex);
                ow_net_session_desc updated{};
                std::memcpy(&updated, payload, sizeof(updated));
                std::memset(updated.password, 0, sizeof(updated.password));
                session = updated;
                enqueue_locked(OW_NET_EVT_SESSION_UPDATED, OW_NET_PEER_HOST, 1u,
                               nullptr, 0u, "");
            }
        } else if (kind == kFrameCtrlGoodbye) {
            std::lock_guard<std::mutex> lk(mutex);
            if (in_session) {
                in_session = false;
                enqueue_locked(OW_NET_EVT_DISCONNECTED, OW_NET_PEER_HOST, 1u,
                               nullptr, 0u, "");
            }
        }
    }

    void attach_dc_callbacks(const std::shared_ptr<rtc::DataChannel> &dc,
                             bool is_reliable,
                             uint32_t peer_id_for_host)
    {
        std::weak_ptr<WebRtcCore> weak_self = shared_from_this();
        dc->onOpen([weak_self, peer_id_for_host]() {
            if (auto self = weak_self.lock()) {
                if (self->is_host) {
                    self->host_check_peer_ready(peer_id_for_host);
                } else {
                    self->cv.notify_all();
                }
            }
        });
        dc->onClosed([weak_self, peer_id_for_host]() {
            if (auto self = weak_self.lock()) {
                if (self->is_host) {
                    self->host_mark_peer_gone(peer_id_for_host);
                } else {
                    {
                        std::lock_guard<std::mutex> lk(self->mutex);
                        if (self->in_session) {
                            self->in_session = false;
                            self->enqueue_locked(OW_NET_EVT_DISCONNECTED, OW_NET_PEER_HOST, 1u,
                                                 nullptr, 0u, "");
                        }
                    }
                    self->cv.notify_all();
                }
            }
        });
        dc->onMessage([weak_self, peer_id_for_host, is_reliable](rtc::message_variant msg) {
            auto self = weak_self.lock();
            if (!self) {
                return;
            }
            if (std::holds_alternative<rtc::binary>(msg)) {
                const auto &bin = std::get<rtc::binary>(msg);
                self->handle_incoming_frame(peer_id_for_host, is_reliable,
                                            reinterpret_cast<const uint8_t *>(bin.data()),
                                            bin.size());
            } else if (std::holds_alternative<std::string>(msg)) {
                const auto &s = std::get<std::string>(msg);
                self->handle_incoming_frame(peer_id_for_host, is_reliable,
                                            reinterpret_cast<const uint8_t *>(s.data()),
                                            s.size());
            }
        });
    }

    int host_handle_offer(const ow_signal_offer_req *req, ow_signal_offer_resp *resp)
    {
        if (req == nullptr || resp == nullptr || req->sdp[0] == '\0') {
            return OW_NET_ERR_INVALID;
        }
        ow_net_guid req_guid{};
        ow_net_guid expected = ow_net_guid_outwars();
        if (ow_net_guid_parse(req->guid, &req_guid) != OW_NET_OK ||
            !ow_net_guid_equal(&req_guid, &expected)) {
            return OW_NET_ERR_INVALID;
        }

        uint32_t assigned_id = OW_NET_PEER_NONE;
        rtc::Configuration rtc_cfg;
        ow_net_session_desc session_snap{};
        auto slot = std::make_shared<PeerSlot>();

        {
            std::lock_guard<std::mutex> lk(mutex);
            if (!in_session || !is_host) {
                return OW_NET_ERR_STATE;
            }
            if (session.password[0] != '\0' &&
                std::strcmp(session.password, req->password) != 0) {
                return OW_NET_ERR_AUTH;
            }
            uint32_t active_guests = 0u;
            for (const auto &kv : host_peers) {
                if (kv.second && !kv.second->closed) {
                    active_guests++;
                }
            }
            if (1u + active_guests >= session.max_players || 1u + active_guests >= OW_NET_MAX_PEERS) {
                return OW_NET_ERR_FULL;
            }
            assigned_id   = next_peer_id++;
            rtc_cfg       = build_rtc_config(ice_servers);
            session_snap  = session;
            slot->peer_id = assigned_id;
            slot->callsign = (req->callsign[0] != '\0') ? req->callsign : "Guest";
            host_peers[assigned_id] = slot;
        }

        struct GatherSync {
            std::mutex              m;
            std::condition_variable cv;
            bool                    done = false;
            std::vector<std::string> candidates;
        };
        auto gsync = std::make_shared<GatherSync>();

        try {
            auto pc = std::make_shared<rtc::PeerConnection>(rtc_cfg);
            {
                std::lock_guard<std::mutex> lk(mutex);
                slot->pc = pc;
            }

            std::weak_ptr<WebRtcCore> weak_self = shared_from_this();
            pc->onGatheringStateChange([gsync](rtc::PeerConnection::GatheringState state) {
                if (state == rtc::PeerConnection::GatheringState::Complete) {
                    std::lock_guard<std::mutex> lk(gsync->m);
                    gsync->done = true;
                    gsync->cv.notify_all();
                }
            });
            pc->onLocalCandidate([gsync](rtc::Candidate cand) {
                std::lock_guard<std::mutex> lk(gsync->m);
                if (gsync->candidates.size() < OW_SIGNAL_MAX_CANDIDATES) {
                    gsync->candidates.push_back(std::string(cand));
                }
            });
            pc->onStateChange([weak_self, assigned_id](rtc::PeerConnection::State state) {
                if (state == rtc::PeerConnection::State::Disconnected ||
                    state == rtc::PeerConnection::State::Failed ||
                    state == rtc::PeerConnection::State::Closed) {
                    if (auto self = weak_self.lock()) {
                        self->host_mark_peer_gone(assigned_id);
                    }
                }
            });
            pc->onDataChannel([weak_self, assigned_id](std::shared_ptr<rtc::DataChannel> dc) {
                auto self = weak_self.lock();
                if (!self || !dc) {
                    return;
                }
                const std::string lbl = dc->label();
                bool is_rel   = (lbl == "ow-rel");
                bool is_unrel = (lbl == "ow-unrel");
                if (!is_rel && !is_unrel) {
                    return;
                }
                std::shared_ptr<PeerSlot> target_slot;
                {
                    std::lock_guard<std::mutex> lk(self->mutex);
                    auto it = self->host_peers.find(assigned_id);
                    if (it == self->host_peers.end() || !it->second || it->second->closed) {
                        return;
                    }
                    target_slot = it->second;
                    if (is_rel) {
                        target_slot->rel_dc = dc;
                    } else {
                        target_slot->unrel_dc = dc;
                    }
                }
                self->attach_dc_callbacks(dc, is_rel, assigned_id);
                if (dc->isOpen()) {
                    self->host_check_peer_ready(assigned_id);
                }
            });

            std::string offer_sdp(req->sdp);
            pc->setRemoteDescription(rtc::Description(offer_sdp, rtc::Description::Type::Offer));
            for (uint32_t i = 0u; i < req->candidate_count && i < OW_SIGNAL_MAX_CANDIDATES; i++) {
                std::string cstr(req->candidates[i]);
                if (!cstr.empty() && offer_sdp.find(cstr) == std::string::npos) {
                    try {
                        pc->addRemoteCandidate(rtc::Candidate(cstr));
                    } catch (...) {}
                }
            }
            pc->setLocalDescription(rtc::Description::Type::Answer);

            {
                std::unique_lock<std::mutex> lk(gsync->m);
                (void)gsync->cv.wait_for(lk, std::chrono::seconds(4),
                                         [&gsync]() { return gsync->done; });
            }

            auto local_desc = pc->localDescription();
            if (!local_desc.has_value()) {
                host_mark_peer_gone(assigned_id);
                return OW_NET_ERR_IO;
            }
            std::string answer_sdp = std::string(*local_desc);
            if (answer_sdp.size() >= sizeof(resp->sdp)) {
                host_mark_peer_gone(assigned_id);
                return OW_NET_ERR_IO;
            }

            resp->peer_id      = assigned_id;
            resp->host_peer_id = OW_NET_PEER_HOST;
            copy_cstr(resp->sdp, sizeof(resp->sdp), answer_sdp.c_str());
            {
                std::lock_guard<std::mutex> lk(gsync->m);
                uint32_t n = 0u;
                for (const auto &c : gsync->candidates) {
                    if (n >= OW_SIGNAL_MAX_CANDIDATES) break;
                    copy_cstr(resp->candidates[n], sizeof(resp->candidates[n]), c.c_str());
                    n++;
                }
                resp->candidate_count = n;
            }
            std::memset(session_snap.password, 0, sizeof(session_snap.password));
            resp->session = session_snap;
            return OW_NET_OK;
        } catch (...) {
            host_mark_peer_gone(assigned_id);
            return OW_NET_ERR_IO;
        }
    }
};

struct WebRtcImpl {
    std::shared_ptr<WebRtcCore> core;
};

int host_offer_trampoline(void *ctx, const ow_signal_offer_req *req, ow_signal_offer_resp *resp)
{
    auto *core = static_cast<WebRtcCore *>(ctx);
    if (core == nullptr) {
        return OW_NET_ERR_STATE;
    }
    return core->host_handle_offer(req, resp);
}

int webrtc_init(ow_net_transport *self, const ow_net_config *cfg)
{
    auto *impl = static_cast<WebRtcImpl *>(self->impl);
    if (impl == nullptr || !impl->core) {
        return OW_NET_ERR_INVALID;
    }

    std::call_once(g_webrtc_logger_once, []() {
        rtc::InitLogger(rtc::LogLevel::Error);
    });

    auto &core = *impl->core;
    std::lock_guard<std::mutex> lk(core.mutex);
    if (core.initialized) {
        return OW_NET_OK;
    }

    g_webrtc_active_instances.fetch_add(1);
    core.local_callsign = "Pilot";
    core.signal_url     = "lan";
    core.ice_servers.clear();
    core.custom_missions_dir.clear();
    core.serve_missions_dir.clear();
    core.connected_endpoint.clear();
    core.lan_port           = OW_NET_DEFAULT_LAN_PORT;
    core.signal_port        = OW_NET_DEFAULT_SIGNAL_PORT;
    core.ephemeral_lan_port = false;
    core.disable_lan_beacon = false;

    if (cfg != nullptr) {
        if (cfg->local_callsign != nullptr && cfg->local_callsign[0] != '\0') {
            core.local_callsign = cfg->local_callsign;
        }
        if (cfg->signal_url != nullptr && cfg->signal_url[0] != '\0') {
            core.signal_url = cfg->signal_url;
        }
        if (cfg->ice_servers != nullptr) {
            core.ice_servers = cfg->ice_servers;
        }
        if (cfg->custom_missions_dir != nullptr) {
            core.custom_missions_dir = cfg->custom_missions_dir;
        }
        if (cfg->serve_missions_dir != nullptr) {
            core.serve_missions_dir = cfg->serve_missions_dir;
        }
        core.lan_port           = cfg->lan_port;
        core.signal_port        = cfg->signal_port;
        core.ephemeral_lan_port = (cfg->ephemeral_lan_port != 0);
        core.disable_lan_beacon = (cfg->disable_lan_beacon != 0);
    }
    if (core.ice_servers.empty()) {
        const char *env_ice = std::getenv("OW_ICE_SERVERS");
        if (env_ice != nullptr && env_ice[0] != '\0') {
            core.ice_servers = env_ice;
        }
    }

    core.initialized = true;
    return OW_NET_OK;
}

void webrtc_leave(ow_net_transport *self)
{
    auto *impl = static_cast<WebRtcImpl *>(self->impl);
    if (impl == nullptr || !impl->core) {
        return;
    }
    auto &core = *impl->core;

    ow_lan_signal_server *srv_to_destroy = nullptr;
    std::vector<std::shared_ptr<PeerSlot>> slots_to_close;
    uint32_t my_id = OW_NET_PEER_NONE;
    bool was_host = false;

    {
        std::lock_guard<std::mutex> lk(core.mutex);
        my_id          = core.local_peer_id;
        was_host       = core.is_host;
        srv_to_destroy = core.signal_srv;
        core.signal_srv = nullptr;

        for (auto &kv : core.host_peers) {
            if (kv.second) {
                slots_to_close.push_back(kv.second);
            }
        }
        core.host_peers.clear();
        if (core.client_host_slot) {
            slots_to_close.push_back(core.client_host_slot);
            core.client_host_slot.reset();
        }
        core.in_session    = false;
        core.is_host       = false;
        core.local_peer_id = OW_NET_PEER_NONE;
        core.connected_endpoint.clear();
    }

    /* Stop signaling server first so no new offers arrive during teardown. */
    if (srv_to_destroy != nullptr) {
        ow_lan_signal_server_destroy(srv_to_destroy);
    }

    /* Notify connected peer(s) of graceful departure before closing DataChannels. */
    if (!slots_to_close.empty() && my_id != OW_NET_PEER_NONE) {
        rtc::binary bye = make_frame(kFrameCtrlGoodbye, true, my_id,
                                     was_host ? OW_NET_PEER_BROADCAST : OW_NET_PEER_HOST,
                                     nullptr, 0u);
        bool sent_any = false;
        for (const auto &s : slots_to_close) {
            if (WebRtcCore::send_on_slot(s, bye, true)) {
                sent_any = true;
            }
        }
        if (sent_any) {
            std::this_thread::sleep_for(std::chrono::milliseconds(15));
        }
    }

    for (auto &s : slots_to_close) {
        s->close_quietly();
    }
    slots_to_close.clear();

    {
        std::lock_guard<std::mutex> lk(core.mutex);
        core.event_queue.clear();
        core.poll_hold.clear();
    }
}

void webrtc_shutdown(ow_net_transport *self)
{
    auto *impl = static_cast<WebRtcImpl *>(self->impl);
    if (impl == nullptr || !impl->core) {
        return;
    }
    webrtc_leave(self);

    bool do_global_cleanup = false;
    {
        std::lock_guard<std::mutex> lk(impl->core->mutex);
        if (impl->core->initialized) {
            impl->core->initialized = false;
            if (g_webrtc_active_instances.fetch_sub(1) == 1) {
                do_global_cleanup = true;
            }
        }
    }
    if (do_global_cleanup) {
        try {
            auto fut = rtc::Cleanup();
            (void)fut.wait_for(std::chrono::seconds(5));
        } catch (...) {}
    }
}

int webrtc_host(ow_net_transport *self, const ow_net_session_desc *desc)
{
    auto *impl = static_cast<WebRtcImpl *>(self->impl);
    if (impl == nullptr || !impl->core) {
        return OW_NET_ERR_INVALID;
    }
    auto &core = *impl->core;

    ow_net_session_desc s{};
    ow_lan_signal_server_cfg scfg{};
    {
        std::lock_guard<std::mutex> lk(core.mutex);
        if (!core.initialized || core.in_session) {
            return OW_NET_ERR_STATE;
        }
        ow_net_session_desc_defaults(&s);
        if (desc != nullptr) {
            s = *desc;
            if (ow_net_guid_is_zero(&s.app_guid)) {
                s.app_guid = ow_net_guid_outwars();
            }
        }
        if (s.max_players == 0u) {
            s.max_players = OW_NET_MAX_PEERS;
        }
        if (s.max_players > OW_NET_MAX_PEERS) {
            return OW_NET_ERR_INVALID;
        }
        s.cur_players = 1u;

        scfg.bind_addr          = nullptr;
        scfg.lan_port           = (core.lan_port != 0u) ? core.lan_port : s.lan_port;
        scfg.http_port          = (core.signal_port != 0u) ? core.signal_port : s.signal_port;
        scfg.ephemeral_lan_port = core.ephemeral_lan_port ? 1 : 0;
        scfg.disable_lan_beacon = core.disable_lan_beacon ? 1 : 0;
        scfg.serve_missions_dir = core.serve_missions_dir.empty() ? nullptr : core.serve_missions_dir.c_str();
        scfg.on_offer           = host_offer_trampoline;
        scfg.offer_ctx          = &core;
    }

    ow_lan_signal_server *srv = nullptr;
    int rc = ow_lan_signal_server_create(&srv, &scfg, &s);
    if (rc != OW_NET_OK) {
        return rc;
    }

    s.signal_port = ow_lan_signal_server_http_port(srv);
    s.lan_port    = ow_lan_signal_server_lan_port(srv);
    if (s.host_addr[0] == '\0') {
        copy_cstr(s.host_addr, sizeof(s.host_addr), "127.0.0.1");
    }
    ow_lan_signal_server_set_session(srv, &s);

    {
        std::lock_guard<std::mutex> lk(core.mutex);
        core.session       = s;
        core.signal_srv    = srv;
        core.is_host       = true;
        core.in_session    = true;
        core.local_peer_id = OW_NET_PEER_HOST;
        core.next_peer_id  = 2u;
    }

    rc = ow_lan_signal_server_start_bg(srv);
    if (rc != OW_NET_OK) {
        webrtc_leave(self);
        return rc;
    }
    return OW_NET_OK;
}

int webrtc_discover(ow_net_transport *self, ow_net_session_desc *out_list,
                    uint32_t max_items, uint32_t *out_count, uint32_t timeout_ms)
{
    auto *impl = static_cast<WebRtcImpl *>(self->impl);
    if (out_count == nullptr) {
        return OW_NET_ERR_INVALID;
    }
    *out_count = 0u;
    if (impl == nullptr || !impl->core) {
        return OW_NET_ERR_INVALID;
    }
    uint16_t port = OW_NET_DEFAULT_LAN_PORT;
    {
        std::lock_guard<std::mutex> lk(impl->core->mutex);
        if (!impl->core->initialized) {
            return OW_NET_ERR_STATE;
        }
        if (impl->core->lan_port != 0u) {
            port = impl->core->lan_port;
        }
    }
    return ow_lan_signal_discover(port, nullptr, timeout_ms, out_list, max_items, out_count);
}

int webrtc_join(ow_net_transport *self, const char *addr_or_session,
                const ow_net_session_desc *desc)
{
    auto *impl = static_cast<WebRtcImpl *>(self->impl);
    if (impl == nullptr || !impl->core) {
        return OW_NET_ERR_INVALID;
    }
    auto &core = *impl->core;

    std::string endpoint;
    std::string callsign;
    std::string password;
    rtc::Configuration rtc_cfg;

    {
        std::lock_guard<std::mutex> lk(core.mutex);
        if (!core.initialized || core.in_session) {
            return OW_NET_ERR_STATE;
        }
        callsign = core.local_callsign;
        rtc_cfg  = build_rtc_config(core.ice_servers);

        if (addr_or_session != nullptr && addr_or_session[0] != '\0') {
            endpoint = addr_or_session;
        } else if (desc != nullptr && desc->host_addr[0] != '\0') {
            endpoint = std::string(desc->host_addr);
            if (desc->signal_port != 0u && endpoint.find(':') == std::string::npos) {
                endpoint += ":" + std::to_string(desc->signal_port);
            }
        } else if (!core.signal_url.empty() && core.signal_url != "lan") {
            endpoint = core.signal_url;
        } else {
            return OW_NET_ERR_INVALID;
        }
        if (desc != nullptr && desc->password[0] != '\0') {
            password = desc->password;
        }
    }

    struct GatherSync {
        std::mutex               m;
        std::condition_variable  cv;
        bool                     done = false;
        std::vector<std::string> candidates;
    };
    auto gsync = std::make_shared<GatherSync>();
    auto slot  = std::make_shared<PeerSlot>();
    slot->peer_id = OW_NET_PEER_HOST;

    try {
        auto pc = std::make_shared<rtc::PeerConnection>(rtc_cfg);
        slot->pc = pc;

        std::weak_ptr<WebRtcCore> weak_self = core.shared_from_this();
        pc->onGatheringStateChange([gsync](rtc::PeerConnection::GatheringState state) {
            if (state == rtc::PeerConnection::GatheringState::Complete) {
                std::lock_guard<std::mutex> lk(gsync->m);
                gsync->done = true;
                gsync->cv.notify_all();
            }
        });
        pc->onLocalCandidate([gsync](rtc::Candidate cand) {
            std::lock_guard<std::mutex> lk(gsync->m);
            if (gsync->candidates.size() < OW_SIGNAL_MAX_CANDIDATES) {
                gsync->candidates.push_back(std::string(cand));
            }
        });
        pc->onStateChange([weak_self](rtc::PeerConnection::State state) {
            if (auto s = weak_self.lock()) {
                if (state == rtc::PeerConnection::State::Disconnected ||
                    state == rtc::PeerConnection::State::Failed ||
                    state == rtc::PeerConnection::State::Closed) {
                    {
                        std::lock_guard<std::mutex> lk(s->mutex);
                        if (s->in_session) {
                            s->in_session = false;
                            s->enqueue_locked(OW_NET_EVT_DISCONNECTED, OW_NET_PEER_HOST, 1u,
                                              nullptr, 0u, "");
                        }
                    }
                    s->cv.notify_all();
                }
            }
        });

        /* Dual DataChannels per peer:
         *   "ow-rel"   -> ordered, reliable
         *   "ow-unrel" -> unordered, maxRetransmits = 0 */
        rtc::DataChannelInit rel_init;
        rel_init.reliability.unordered = false;
        slot->rel_dc = pc->createDataChannel("ow-rel", rel_init);

        rtc::DataChannelInit unrel_init;
        unrel_init.reliability.unordered      = true;
        unrel_init.reliability.maxRetransmits = 0u;
        slot->unrel_dc = pc->createDataChannel("ow-unrel", unrel_init);

        core.attach_dc_callbacks(slot->rel_dc, true, OW_NET_PEER_HOST);
        core.attach_dc_callbacks(slot->unrel_dc, false, OW_NET_PEER_HOST);

        pc->setLocalDescription(rtc::Description::Type::Offer);

        {
            std::unique_lock<std::mutex> lk(gsync->m);
            (void)gsync->cv.wait_for(lk, std::chrono::seconds(4),
                                     [&gsync]() { return gsync->done; });
        }

        auto local_desc = pc->localDescription();
        if (!local_desc.has_value()) {
            slot->close_quietly();
            return OW_NET_ERR_IO;
        }

        auto req  = std::make_unique<ow_signal_offer_req>();
        auto resp = std::make_unique<ow_signal_offer_resp>();
        std::memset(req.get(), 0, sizeof(*req));
        std::memset(resp.get(), 0, sizeof(*resp));

        copy_cstr(req->guid, sizeof(req->guid), OW_OUTWARS_APP_GUID_STR);
        copy_cstr(req->callsign, sizeof(req->callsign), callsign.c_str());
        copy_cstr(req->password, sizeof(req->password), password.c_str());
        std::string offer_sdp = std::string(*local_desc);
        copy_cstr(req->sdp, sizeof(req->sdp), offer_sdp.c_str());
        {
            std::lock_guard<std::mutex> lk(gsync->m);
            uint32_t n = 0u;
            for (const auto &c : gsync->candidates) {
                if (n >= OW_SIGNAL_MAX_CANDIDATES) break;
                copy_cstr(req->candidates[n], sizeof(req->candidates[n]), c.c_str());
                n++;
            }
            req->candidate_count = n;
        }

        int hrc = ow_lan_signal_http_post_offer(endpoint.c_str(), 5000u, req.get(), resp.get());
        if (hrc != OW_NET_OK) {
            slot->close_quietly();
            return hrc;
        }

        std::string answer_sdp(resp->sdp);
        pc->setRemoteDescription(rtc::Description(answer_sdp, rtc::Description::Type::Answer));
        for (uint32_t i = 0u; i < resp->candidate_count && i < OW_SIGNAL_MAX_CANDIDATES; i++) {
            std::string cstr(resp->candidates[i]);
            if (!cstr.empty() && answer_sdp.find(cstr) == std::string::npos) {
                try {
                    pc->addRemoteCandidate(rtc::Candidate(cstr));
                } catch (...) {}
            }
        }

        {
            std::unique_lock<std::mutex> lk(core.mutex);
            bool opened = core.cv.wait_for(lk, std::chrono::seconds(6), [&]() {
                auto st = pc->state();
                if (st == rtc::PeerConnection::State::Failed ||
                    st == rtc::PeerConnection::State::Closed) {
                    return true;
                }
                return slot->rel_dc && slot->unrel_dc &&
                       slot->rel_dc->isOpen() && slot->unrel_dc->isOpen();
            });
            if (!opened || !slot->rel_dc->isOpen() || !slot->unrel_dc->isOpen()) {
                lk.unlock();
                slot->close_quietly();
                return OW_NET_ERR_TIMEOUT;
            }
            slot->ready             = true;
            core.client_host_slot   = slot;
            core.in_session         = true;
            core.is_host            = false;
            core.local_peer_id      = resp->peer_id;
            core.session            = resp->session;
            core.connected_endpoint = endpoint;
            {
                char host_ip[128];
                uint16_t hport = 0u;
                if (ow_lan_signal_parse_endpoint(endpoint.c_str(), OW_NET_DEFAULT_SIGNAL_PORT,
                                                 host_ip, sizeof(host_ip), &hport,
                                                 nullptr, 0u) == OW_NET_OK) {
                    copy_cstr(core.session.host_addr, sizeof(core.session.host_addr), host_ip);
                    core.session.signal_port = hport;
                }
            }
            core.enqueue_locked(OW_NET_EVT_PEER_JOIN, OW_NET_PEER_HOST, 1u, nullptr, 0u, "Host");
        }
        return OW_NET_OK;
    } catch (...) {
        slot->close_quietly();
        return OW_NET_ERR_IO;
    }
}

int webrtc_send(ow_net_transport *self, uint32_t peer_id,
                const void *bytes, uint32_t len, int reliable)
{
    auto *impl = static_cast<WebRtcImpl *>(self->impl);
    if (impl == nullptr || !impl->core) {
        return OW_NET_ERR_INVALID;
    }
    if ((bytes == nullptr && len > 0u) || len > OW_NET_MAX_PACKET_BYTES) {
        return OW_NET_ERR_INVALID;
    }

    auto &core = *impl->core;
    std::vector<std::shared_ptr<PeerSlot>> targets;
    uint32_t src_id = OW_NET_PEER_NONE;
    bool rel_flag = (reliable != 0);

    {
        std::lock_guard<std::mutex> lk(core.mutex);
        if (!core.initialized || !core.in_session) {
            return OW_NET_ERR_STATE;
        }
        src_id = core.local_peer_id;
        if (peer_id == src_id) {
            return OW_NET_ERR_INVALID;
        }
        if (core.is_host) {
            if (peer_id == OW_NET_PEER_BROADCAST) {
                for (const auto &kv : core.host_peers) {
                    if (kv.second && !kv.second->closed && kv.second->ready) {
                        targets.push_back(kv.second);
                    }
                }
            } else {
                auto it = core.host_peers.find(peer_id);
                if (it == core.host_peers.end() || !it->second ||
                    it->second->closed || !it->second->ready) {
                    return OW_NET_ERR_NOT_FOUND;
                }
                targets.push_back(it->second);
            }
        } else {
            if (!core.client_host_slot || core.client_host_slot->closed) {
                return OW_NET_ERR_CLOSED;
            }
            targets.push_back(core.client_host_slot);
        }
    }

    rtc::binary frame = make_frame(kFrameData, rel_flag, src_id, peer_id, bytes, len);
    for (const auto &slot : targets) {
        if (!WebRtcCore::send_on_slot(slot, frame, rel_flag)) {
            return OW_NET_ERR_IO;
        }
    }
    return OW_NET_OK;
}

uint32_t webrtc_poll(ow_net_transport *self, ow_net_event *out_events, uint32_t max_events)
{
    auto *impl = static_cast<WebRtcImpl *>(self->impl);
    if (impl == nullptr || !impl->core || out_events == nullptr || max_events == 0u) {
        return 0u;
    }
    auto &core = *impl->core;
    std::lock_guard<std::mutex> lk(core.mutex);
    core.poll_hold.clear();

    uint32_t n = 0u;
    while (n < max_events && !core.event_queue.empty()) {
        QueuedEvent ev = std::move(core.event_queue.front());
        core.event_queue.pop_front();

        std::memset(&out_events[n], 0, sizeof(out_events[n]));
        out_events[n].type     = ev.type;
        out_events[n].peer_id  = ev.peer_id;
        out_events[n].reliable = ev.reliable;
        out_events[n].data_len = static_cast<uint32_t>(ev.data.size());
        copy_cstr(out_events[n].peer_name, sizeof(out_events[n].peer_name), ev.peer_name.c_str());

        if (!ev.data.empty()) {
            core.poll_hold.push_back(std::move(ev.data));
            out_events[n].data = core.poll_hold.back().data();
        }
        n++;
    }
    return n;
}

uint32_t webrtc_local_peer_id(const ow_net_transport *self)
{
    auto *impl = static_cast<const WebRtcImpl *>(self->impl);
    if (impl == nullptr || !impl->core) {
        return OW_NET_PEER_NONE;
    }
    std::lock_guard<std::mutex> lk(impl->core->mutex);
    return impl->core->in_session ? impl->core->local_peer_id : OW_NET_PEER_NONE;
}

int webrtc_get_session_desc(const ow_net_transport *self, ow_net_session_desc *out_desc)
{
    auto *impl = static_cast<const WebRtcImpl *>(self->impl);
    if (out_desc == nullptr) {
        return OW_NET_ERR_INVALID;
    }
    if (impl == nullptr || !impl->core) {
        return OW_NET_ERR_INVALID;
    }
    std::lock_guard<std::mutex> lk(impl->core->mutex);
    if (!impl->core->in_session) {
        return OW_NET_ERR_STATE;
    }
    *out_desc = impl->core->session;
    return OW_NET_OK;
}

int webrtc_set_session_desc(ow_net_transport *self, const ow_net_session_desc *desc)
{
    auto *impl = static_cast<WebRtcImpl *>(self->impl);
    if (desc == nullptr || impl == nullptr || !impl->core) {
        return OW_NET_ERR_INVALID;
    }
    auto &core = *impl->core;
    std::vector<std::shared_ptr<PeerSlot>> peers;
    ow_net_session_desc updated{};

    {
        std::lock_guard<std::mutex> lk(core.mutex);
        if (!core.in_session || !core.is_host) {
            return OW_NET_ERR_STATE;
        }
        updated = *desc;
        if (ow_net_guid_is_zero(&updated.app_guid)) {
            updated.app_guid = core.session.app_guid;
        }
        if (updated.max_players == 0u) {
            updated.max_players = core.session.max_players;
        }
        if (updated.max_players > OW_NET_MAX_PEERS) {
            return OW_NET_ERR_INVALID;
        }
        updated.cur_players = core.session.cur_players;
        updated.signal_port = core.session.signal_port;
        updated.lan_port    = core.session.lan_port;
        core.session        = updated;
        if (core.signal_srv != nullptr) {
            ow_lan_signal_server_set_session(core.signal_srv, &core.session);
        }
        for (const auto &kv : core.host_peers) {
            if (kv.second && !kv.second->closed && kv.second->ready) {
                peers.push_back(kv.second);
            }
        }
    }

    std::memset(updated.password, 0, sizeof(updated.password));
    rtc::binary frame = make_frame(kFrameCtrlSession, true, OW_NET_PEER_HOST,
                                   OW_NET_PEER_BROADCAST, &updated, sizeof(updated));
    for (const auto &p : peers) {
        (void)WebRtcCore::send_on_slot(p, frame, true);
    }
    return OW_NET_OK;
}

int webrtc_download_mission(ow_net_transport *self, const char *url_or_name,
                            const char *dest_name, char *out_saved_path, size_t out_cap)
{
    auto *impl = static_cast<WebRtcImpl *>(self->impl);
    if (impl == nullptr || !impl->core || url_or_name == nullptr || dest_name == nullptr) {
        return OW_NET_ERR_INVALID;
    }
    std::string custom_dir;
    std::string endpoint;
    {
        std::lock_guard<std::mutex> lk(impl->core->mutex);
        if (!impl->core->initialized) {
            return OW_NET_ERR_STATE;
        }
        custom_dir = impl->core->custom_missions_dir;
        endpoint   = impl->core->connected_endpoint;
        if (endpoint.empty() && impl->core->in_session &&
            impl->core->session.host_addr[0] != '\0' &&
            impl->core->session.signal_port != 0u) {
            endpoint = std::string(impl->core->session.host_addr) + ":" +
                       std::to_string(impl->core->session.signal_port);
        }
    }
    if (custom_dir.empty()) {
        return OW_NET_ERR_STATE;
    }

    std::string full_url;
    if (std::strncmp(url_or_name, "http://", 7u) == 0 ||
        std::strncmp(url_or_name, "https://", 8u) == 0) {
        full_url = url_or_name;
    } else {
        if (endpoint.empty()) {
            return OW_NET_ERR_STATE;
        }
        if (endpoint.rfind("http://", 0u) != 0u && endpoint.rfind("https://", 0u) != 0u) {
            full_url = "http://" + endpoint;
        } else {
            full_url = endpoint;
        }
        if (!full_url.empty() && full_url.back() == '/') {
            full_url.pop_back();
        }
        full_url += "/mission/";
        full_url += url_or_name;
    }

    ow_net_http_download_result res{};
    int rc = ow_net_http_download_mission(full_url.c_str(), custom_dir.c_str(),
                                          dest_name, 10000u, &res);
    if (rc == OW_NET_OK && out_saved_path != nullptr && out_cap > 0u) {
        copy_cstr(out_saved_path, out_cap, res.saved_path);
    }
    return rc;
}

void webrtc_destroy(ow_net_transport *self)
{
    if (self == nullptr) {
        return;
    }
    webrtc_shutdown(self);
    auto *impl = static_cast<WebRtcImpl *>(self->impl);
    delete impl;
    std::free(self);
}

const ow_net_transport_vtbl g_webrtc_vtbl = {
    "webrtc",
    webrtc_init,
    webrtc_shutdown,
    webrtc_host,
    webrtc_discover,
    webrtc_join,
    webrtc_leave,
    webrtc_send,
    webrtc_poll,
    webrtc_local_peer_id,
    webrtc_get_session_desc,
    webrtc_set_session_desc,
    webrtc_download_mission,
    webrtc_destroy
};

} // namespace

extern "C" ow_net_transport *ow_net_create_webrtc(void)
{
    auto *t = static_cast<ow_net_transport *>(std::calloc(1u, sizeof(ow_net_transport)));
    if (t == nullptr) {
        return nullptr;
    }
    auto *impl = new (std::nothrow) WebRtcImpl();
    if (impl == nullptr) {
        std::free(t);
        return nullptr;
    }
    impl->core = std::make_shared<WebRtcCore>();
    t->vtbl    = &g_webrtc_vtbl;
    t->impl    = impl;
    return t;
}

#else /* OW_HAVE_WEBRTC == 0: compile-safe stub */

extern "C" ow_net_transport *ow_net_create_webrtc(void)
{
    return nullptr;
}

#endif /* OW_HAVE_WEBRTC */
