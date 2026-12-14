#include "net/ow_net_transport.h"

#include <stdlib.h>
#include <string.h>

/* ---------------------------------------------------------------------------
 * In-process 2..8 peer star router with optional simulated latency / drop.
 * Zero sockets, zero threads, 100% deterministic.
 * --------------------------------------------------------------------------- */

typedef struct lb_queued_event {
    uint64_t                deliver_at_ms;
    uint32_t                type;
    uint32_t                peer_id;
    uint32_t                reliable;
    uint32_t                data_len;
    uint8_t                *data;
    char                    peer_name[OW_NET_NAME_CAP];
    struct lb_queued_event *next;
} lb_queued_event;

typedef struct lb_peer_impl lb_peer_impl;

struct ow_net_loopback_hub {
    int                 active;
    ow_net_session_desc session;
    uint32_t            next_peer_id;
    uint32_t            instance_seq;
    lb_peer_impl       *peers[OW_NET_MAX_PEERS];
    uint32_t            peer_count;

    /* Deterministic simulation state */
    uint64_t            now_ms;
    uint32_t            latency_ms;
    uint32_t            unrel_drop_pct;
    uint32_t            rng_state;
};

struct lb_peer_impl {
    int                  initialized;
    int                  in_session;
    int                  is_host;
    uint32_t             peer_id;
    char                 callsign[OW_NET_NAME_CAP];
    ow_net_loopback_hub *hub;
    ow_net_session_desc  cached_session;

    /* Pending event queue (FIFO by insertion, released when hub->now_ms >= deliver_at_ms) */
    lb_queued_event     *queue_head;
    lb_queued_event     *queue_tail;

    /* Scratch payload buffers returned by the most recent poll() call */
    uint8_t            **poll_bufs;
    uint32_t             poll_buf_count;
};

static ow_net_loopback_hub g_default_hub = {
    0,
    { { 0u, 0u, 0u, { 0u } }, { 0u, 0u, 0u, { 0u } }, "", "", "", "", 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u },
    2u,
    1u,
    { NULL },
    0u,
    0u,
    0u,
    0u,
    0x13579BDFu
};

static void copy_str_safe(char *dst, size_t cap, const char *src)
{
    size_t len;
    if (dst == NULL || cap == 0u) {
        return;
    }
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }
    len = strlen(src);
    if (len >= cap) {
        len = cap - 1u;
    }
    if (len > 0u) {
        memcpy(dst, src, len);
    }
    dst[len] = '\0';
}

static uint32_t hub_rng_next(ow_net_loopback_hub *hub)
{
    uint32_t x = hub->rng_state;
    if (x == 0u) {
        x = 0x2468ACE1u;
    }
    x ^= x << 13u;
    x ^= x >> 17u;
    x ^= x << 5u;
    hub->rng_state = x;
    return x;
}

static void lb_clear_poll_bufs(lb_peer_impl *st)
{
    uint32_t i;
    if (st->poll_bufs != NULL) {
        for (i = 0u; i < st->poll_buf_count; i++) {
            free(st->poll_bufs[i]);
        }
        free(st->poll_bufs);
        st->poll_bufs = NULL;
    }
    st->poll_buf_count = 0u;
}

static void lb_clear_queue(lb_peer_impl *st)
{
    lb_queued_event *cur = st->queue_head;
    while (cur != NULL) {
        lb_queued_event *next = cur->next;
        free(cur->data);
        free(cur);
        cur = next;
    }
    st->queue_head = NULL;
    st->queue_tail = NULL;
}

static int lb_enqueue(lb_peer_impl *dst, uint64_t deliver_at_ms, uint32_t type,
                      uint32_t peer_id, uint32_t reliable, const void *data,
                      uint32_t len, const char *peer_name)
{
    lb_queued_event *ev = (lb_queued_event *)calloc(1u, sizeof(*ev));
    if (ev == NULL) {
        return OW_NET_ERR_NOMEM;
    }
    ev->deliver_at_ms = deliver_at_ms;
    ev->type          = type;
    ev->peer_id       = peer_id;
    ev->reliable      = reliable;
    ev->data_len      = len;
    if (peer_name != NULL) {
        copy_str_safe(ev->peer_name, sizeof(ev->peer_name), peer_name);
    }
    if (len > 0u && data != NULL) {
        ev->data = (uint8_t *)malloc(len);
        if (ev->data == NULL) {
            free(ev);
            return OW_NET_ERR_NOMEM;
        }
        memcpy(ev->data, data, len);
    }
    if (dst->queue_tail == NULL) {
        dst->queue_head = ev;
        dst->queue_tail = ev;
    } else {
        dst->queue_tail->next = ev;
        dst->queue_tail = ev;
    }
    return OW_NET_OK;
}

static lb_peer_impl *hub_find_peer(ow_net_loopback_hub *hub, uint32_t peer_id)
{
    uint32_t i;
    for (i = 0u; i < hub->peer_count; i++) {
        if (hub->peers[i] != NULL && hub->peers[i]->peer_id == peer_id) {
            return hub->peers[i];
        }
    }
    return NULL;
}

static void hub_remove_peer(ow_net_loopback_hub *hub, lb_peer_impl *peer)
{
    uint32_t i;
    for (i = 0u; i < hub->peer_count; i++) {
        if (hub->peers[i] == peer) {
            uint32_t j;
            for (j = i + 1u; j < hub->peer_count; j++) {
                hub->peers[j - 1u] = hub->peers[j];
            }
            hub->peer_count--;
            hub->peers[hub->peer_count] = NULL;
            break;
        }
    }
}

/* ---------------------------------------------------------------------------
 * Public Loopback Hub Controls
 * --------------------------------------------------------------------------- */

ow_net_loopback_hub *ow_net_loopback_hub_create(void)
{
    ow_net_loopback_hub *hub = (ow_net_loopback_hub *)calloc(1u, sizeof(*hub));
    if (hub == NULL) {
        return NULL;
    }
    hub->next_peer_id = 2u;
    hub->instance_seq = 1u;
    hub->rng_state    = 0x13579BDFu;
    return hub;
}

void ow_net_loopback_hub_destroy(ow_net_loopback_hub *hub)
{
    uint32_t i;
    if (hub == NULL) {
        return;
    }
    for (i = 0u; i < hub->peer_count; i++) {
        if (hub->peers[i] != NULL) {
            hub->peers[i]->in_session = 0;
            hub->peers[i]->is_host    = 0;
            hub->peers[i]->peer_id    = OW_NET_PEER_NONE;
            hub->peers[i]->hub        = NULL;
        }
    }
    free(hub);
}

void ow_net_loopback_hub_set_sim(ow_net_loopback_hub *hub, uint32_t latency_ms,
                                 uint32_t unrel_drop_pct, uint32_t rng_seed)
{
    if (hub == NULL) {
        hub = &g_default_hub;
    }
    hub->latency_ms     = latency_ms;
    hub->unrel_drop_pct = (unrel_drop_pct > 100u) ? 100u : unrel_drop_pct;
    hub->rng_state      = (rng_seed != 0u) ? rng_seed : 0x13579BDFu;
}

void ow_net_loopback_hub_advance_ms(ow_net_loopback_hub *hub, uint32_t delta_ms)
{
    if (hub == NULL) {
        hub = &g_default_hub;
    }
    hub->now_ms += (uint64_t)delta_ms;
}

uint64_t ow_net_loopback_hub_now_ms(const ow_net_loopback_hub *hub)
{
    if (hub == NULL) {
        hub = &g_default_hub;
    }
    return hub->now_ms;
}

/* ---------------------------------------------------------------------------
 * Loopback Transport Methods
 * --------------------------------------------------------------------------- */

static int lb_init(ow_net_transport *self, const ow_net_config *cfg)
{
    lb_peer_impl *st = (lb_peer_impl *)self->impl;
    if (st == NULL) {
        return OW_NET_ERR_INVALID;
    }
    lb_clear_queue(st);
    lb_clear_poll_bufs(st);
    st->in_session = 0;
    st->is_host    = 0;
    st->peer_id    = OW_NET_PEER_NONE;
    st->hub        = &g_default_hub;
    copy_str_safe(st->callsign, sizeof(st->callsign), "Pilot");

    if (cfg != NULL) {
        if (cfg->backend_ctx != NULL) {
            st->hub = (ow_net_loopback_hub *)cfg->backend_ctx;
        }
        if (cfg->local_callsign != NULL && cfg->local_callsign[0] != '\0') {
            copy_str_safe(st->callsign, sizeof(st->callsign), cfg->local_callsign);
        }
    }
    if (st->hub->next_peer_id < 2u) {
        st->hub->next_peer_id = 2u;
    }
    st->initialized = 1;
    return OW_NET_OK;
}

static void lb_leave(ow_net_transport *self)
{
    lb_peer_impl *st = (lb_peer_impl *)self->impl;
    ow_net_loopback_hub *hub;
    uint32_t i;

    if (st == NULL || !st->in_session) {
        return;
    }
    hub = st->hub;
    if (hub != NULL) {
        if (st->is_host) {
            /* Host teardown: notify all guests with DISCONNECTED and close session. */
            for (i = 0u; i < hub->peer_count; i++) {
                lb_peer_impl *p = hub->peers[i];
                if (p != NULL && p != st) {
                    (void)lb_enqueue(p, hub->now_ms, OW_NET_EVT_DISCONNECTED,
                                     st->peer_id, 1u, NULL, 0u, st->callsign);
                    p->in_session = 0;
                    p->peer_id    = OW_NET_PEER_NONE;
                }
                hub->peers[i] = NULL;
            }
            hub->peer_count = 0u;
            hub->active     = 0;
            hub->session.cur_players = 0u;
        } else {
            uint32_t leaving_id = st->peer_id;
            hub_remove_peer(hub, st);
            hub->session.cur_players = hub->peer_count;
            for (i = 0u; i < hub->peer_count; i++) {
                if (hub->peers[i] != NULL) {
                    hub->peers[i]->cached_session = hub->session;
                    (void)lb_enqueue(hub->peers[i], hub->now_ms, OW_NET_EVT_PEER_LEAVE,
                                     leaving_id, 1u, NULL, 0u, st->callsign);
                }
            }
        }
    }

    st->in_session = 0;
    st->is_host    = 0;
    st->peer_id    = OW_NET_PEER_NONE;
    lb_clear_queue(st);
    lb_clear_poll_bufs(st);
}

static void lb_shutdown(ow_net_transport *self)
{
    lb_peer_impl *st = (lb_peer_impl *)self->impl;
    if (st == NULL) {
        return;
    }
    lb_leave(self);
    lb_clear_queue(st);
    lb_clear_poll_bufs(st);
    st->initialized = 0;
}

static int lb_host(ow_net_transport *self, const ow_net_session_desc *desc)
{
    lb_peer_impl *st = (lb_peer_impl *)self->impl;
    ow_net_loopback_hub *hub;
    ow_net_session_desc s;

    if (st == NULL || !st->initialized || st->hub == NULL) {
        return OW_NET_ERR_STATE;
    }
    if (st->in_session) {
        return OW_NET_ERR_STATE;
    }
    hub = st->hub;
    if (hub->active) {
        return OW_NET_ERR_STATE;
    }

    ow_net_session_desc_defaults(&s);
    if (desc != NULL) {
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
    if (ow_net_guid_is_zero(&s.instance_guid)) {
        uint32_t seq = hub->instance_seq++;
        s.instance_guid.data1    = 0x4F574C42u; /* "OWLB" */
        s.instance_guid.data2    = (uint16_t)(seq & 0xFFFFu);
        s.instance_guid.data3    = 0x3D00u;
        s.instance_guid.data4[0] = (uint8_t)((seq >> 16u) & 0xFFu);
        s.instance_guid.data4[7] = (uint8_t)(seq & 0xFFu);
    }
    if (s.host_addr[0] == '\0') {
        copy_str_safe(s.host_addr, sizeof(s.host_addr), "loopback://host");
    }
    s.cur_players = 1u;

    hub->active     = 1;
    hub->session    = s;
    hub->peers[0]   = st;
    hub->peer_count = 1u;
    if (hub->next_peer_id < 2u) {
        hub->next_peer_id = 2u;
    }

    st->in_session     = 1;
    st->is_host        = 1;
    st->peer_id        = OW_NET_PEER_HOST;
    st->cached_session = s;
    return OW_NET_OK;
}

static int lb_discover(ow_net_transport *self, ow_net_session_desc *out_list,
                       uint32_t max_items, uint32_t *out_count, uint32_t timeout_ms)
{
    lb_peer_impl *st = (lb_peer_impl *)self->impl;
    (void)timeout_ms;
    if (out_count == NULL) {
        return OW_NET_ERR_INVALID;
    }
    *out_count = 0u;
    if (st == NULL || !st->initialized || st->hub == NULL) {
        return OW_NET_ERR_STATE;
    }
    if (!st->hub->active) {
        return OW_NET_OK;
    }
    if (max_items > 0u && out_list != NULL) {
        out_list[0] = st->hub->session;
        /* Never leak session password over discovery. */
        memset(out_list[0].password, 0, sizeof(out_list[0].password));
        *out_count = 1u;
    }
    return OW_NET_OK;
}

static int lb_join(ow_net_transport *self, const char *addr_or_session,
                   const ow_net_session_desc *desc)
{
    lb_peer_impl *st = (lb_peer_impl *)self->impl;
    ow_net_loopback_hub *hub;
    uint32_t new_id;
    uint32_t i;
    (void)addr_or_session;

    if (st == NULL || !st->initialized || st->hub == NULL) {
        return OW_NET_ERR_STATE;
    }
    if (st->in_session) {
        return OW_NET_ERR_STATE;
    }
    hub = st->hub;
    if (!hub->active) {
        return OW_NET_ERR_NOT_FOUND;
    }
    if (desc != NULL) {
        if (!ow_net_guid_is_zero(&desc->app_guid) &&
            !ow_net_guid_equal(&desc->app_guid, &hub->session.app_guid)) {
            return OW_NET_ERR_INVALID;
        }
        if (!ow_net_guid_is_zero(&desc->instance_guid) &&
            !ow_net_guid_equal(&desc->instance_guid, &hub->session.instance_guid)) {
            return OW_NET_ERR_NOT_FOUND;
        }
        if (hub->session.password[0] != '\0' &&
            strcmp(hub->session.password, desc->password) != 0) {
            return OW_NET_ERR_AUTH;
        }
    } else if (hub->session.password[0] != '\0') {
        return OW_NET_ERR_AUTH;
    }

    if (hub->peer_count >= hub->session.max_players || hub->peer_count >= OW_NET_MAX_PEERS) {
        return OW_NET_ERR_FULL;
    }

    new_id = hub->next_peer_id++;
    if (new_id == OW_NET_PEER_NONE || new_id == OW_NET_PEER_HOST ||
        new_id == OW_NET_PEER_BROADCAST) {
        new_id = 2u;
        hub->next_peer_id = 3u;
    }

    st->in_session = 1;
    st->is_host    = 0;
    st->peer_id    = new_id;

    hub->peers[hub->peer_count++] = st;
    hub->session.cur_players = hub->peer_count;
    st->cached_session = hub->session;
    memset(st->cached_session.password, 0, sizeof(st->cached_session.password));

    /* Star membership notifications: existing peers see new peer; new peer sees existing peers. */
    for (i = 0u; i + 1u < hub->peer_count; i++) {
        lb_peer_impl *other = hub->peers[i];
        if (other != NULL) {
            other->cached_session = hub->session;
            if (!other->is_host) {
                memset(other->cached_session.password, 0, sizeof(other->cached_session.password));
            }
            (void)lb_enqueue(other, hub->now_ms, OW_NET_EVT_PEER_JOIN,
                             st->peer_id, 1u, NULL, 0u, st->callsign);
            (void)lb_enqueue(st, hub->now_ms, OW_NET_EVT_PEER_JOIN,
                             other->peer_id, 1u, NULL, 0u, other->callsign);
        }
    }

    return OW_NET_OK;
}

static int lb_deliver_one(ow_net_loopback_hub *hub, lb_peer_impl *src,
                          lb_peer_impl *dst, const void *bytes, uint32_t len, int reliable)
{
    uint64_t deliver_at;

    if (!reliable && hub->unrel_drop_pct > 0u) {
        uint32_t roll = hub_rng_next(hub) % 100u;
        if (roll < hub->unrel_drop_pct) {
            return OW_NET_OK; /* simulated unreliable packet drop */
        }
    }

    /* Star routing: guest->guest traverses two hops (guest->host->guest) when latency > 0. */
    deliver_at = hub->now_ms + (uint64_t)hub->latency_ms;
    if (!src->is_host && !dst->is_host) {
        deliver_at += (uint64_t)hub->latency_ms;
    }
    return lb_enqueue(dst, deliver_at, OW_NET_EVT_DATA, src->peer_id,
                      reliable ? 1u : 0u, bytes, len, src->callsign);
}

static int lb_send(ow_net_transport *self, uint32_t peer_id,
                   const void *bytes, uint32_t len, int reliable)
{
    lb_peer_impl *st = (lb_peer_impl *)self->impl;
    ow_net_loopback_hub *hub;
    uint32_t i;

    if (st == NULL || !st->initialized || !st->in_session || st->hub == NULL) {
        return OW_NET_ERR_STATE;
    }
    if ((bytes == NULL && len > 0u) || len > OW_NET_MAX_PACKET_BYTES) {
        return OW_NET_ERR_INVALID;
    }
    hub = st->hub;
    if (!hub->active) {
        return OW_NET_ERR_CLOSED;
    }

    if (peer_id == OW_NET_PEER_BROADCAST) {
        for (i = 0u; i < hub->peer_count; i++) {
            lb_peer_impl *dst = hub->peers[i];
            if (dst != NULL && dst != st) {
                int rc = lb_deliver_one(hub, st, dst, bytes, len, reliable);
                if (rc != OW_NET_OK) {
                    return rc;
                }
            }
        }
        return OW_NET_OK;
    }

    if (peer_id == st->peer_id) {
        return OW_NET_ERR_INVALID;
    }

    {
        lb_peer_impl *dst = hub_find_peer(hub, peer_id);
        if (dst == NULL) {
            return OW_NET_ERR_NOT_FOUND;
        }
        return lb_deliver_one(hub, st, dst, bytes, len, reliable);
    }
}

static uint32_t lb_poll(ow_net_transport *self, ow_net_event *out_events, uint32_t max_events)
{
    lb_peer_impl *st = (lb_peer_impl *)self->impl;
    uint64_t now_ms;
    uint32_t out_n = 0u;
    lb_queued_event *prev = NULL;
    lb_queued_event *cur;

    if (st == NULL || !st->initialized || out_events == NULL || max_events == 0u) {
        return 0u;
    }
    lb_clear_poll_bufs(st);

    now_ms = (st->hub != NULL) ? st->hub->now_ms : 0u;
    st->poll_bufs = (uint8_t **)calloc(max_events, sizeof(uint8_t *));
    if (st->poll_bufs == NULL) {
        return 0u;
    }

    cur = st->queue_head;
    while (cur != NULL && out_n < max_events) {
        if (cur->deliver_at_ms <= now_ms) {
            lb_queued_event *next = cur->next;
            if (prev == NULL) {
                st->queue_head = next;
            } else {
                prev->next = next;
            }
            if (cur == st->queue_tail) {
                st->queue_tail = prev;
            }

            memset(&out_events[out_n], 0, sizeof(out_events[out_n]));
            out_events[out_n].type     = cur->type;
            out_events[out_n].peer_id  = cur->peer_id;
            out_events[out_n].reliable = cur->reliable;
            out_events[out_n].data_len = cur->data_len;
            out_events[out_n].data     = cur->data;
            copy_str_safe(out_events[out_n].peer_name,
                          sizeof(out_events[out_n].peer_name), cur->peer_name);

            if (cur->data != NULL) {
                st->poll_bufs[st->poll_buf_count++] = cur->data;
            }
            free(cur);
            out_n++;
            cur = next;
        } else {
            prev = cur;
            cur  = cur->next;
        }
    }

    return out_n;
}

static uint32_t lb_local_peer_id(const ow_net_transport *self)
{
    const lb_peer_impl *st = (const lb_peer_impl *)self->impl;
    if (st == NULL || !st->in_session) {
        return OW_NET_PEER_NONE;
    }
    return st->peer_id;
}

static int lb_get_session_desc(const ow_net_transport *self, ow_net_session_desc *out_desc)
{
    const lb_peer_impl *st = (const lb_peer_impl *)self->impl;
    if (out_desc == NULL) {
        return OW_NET_ERR_INVALID;
    }
    if (st == NULL || !st->initialized || !st->in_session) {
        return OW_NET_ERR_STATE;
    }
    *out_desc = st->cached_session;
    return OW_NET_OK;
}

static int lb_set_session_desc(ow_net_transport *self, const ow_net_session_desc *desc)
{
    lb_peer_impl *st = (lb_peer_impl *)self->impl;
    ow_net_loopback_hub *hub;
    ow_net_session_desc updated;
    uint32_t i;

    if (desc == NULL) {
        return OW_NET_ERR_INVALID;
    }
    if (st == NULL || !st->initialized || !st->in_session || !st->is_host || st->hub == NULL) {
        return OW_NET_ERR_STATE;
    }
    hub = st->hub;
    updated = *desc;
    if (ow_net_guid_is_zero(&updated.app_guid)) {
        updated.app_guid = hub->session.app_guid;
    }
    if (ow_net_guid_is_zero(&updated.instance_guid)) {
        updated.instance_guid = hub->session.instance_guid;
    }
    if (updated.max_players == 0u) {
        updated.max_players = hub->session.max_players;
    }
    if (updated.max_players > OW_NET_MAX_PEERS || updated.max_players < hub->peer_count) {
        return OW_NET_ERR_INVALID;
    }
    updated.cur_players = hub->peer_count;
    if (updated.host_addr[0] == '\0') {
        copy_str_safe(updated.host_addr, sizeof(updated.host_addr), hub->session.host_addr);
    }

    hub->session = updated;
    st->cached_session = updated;

    for (i = 0u; i < hub->peer_count; i++) {
        lb_peer_impl *p = hub->peers[i];
        if (p != NULL && p != st) {
            p->cached_session = updated;
            memset(p->cached_session.password, 0, sizeof(p->cached_session.password));
            (void)lb_enqueue(p, hub->now_ms, OW_NET_EVT_SESSION_UPDATED,
                             st->peer_id, 1u, NULL, 0u, st->callsign);
        }
    }
    return OW_NET_OK;
}

static int lb_download_mission(ow_net_transport *self, const char *url_or_name,
                               const char *dest_name, char *out_saved_path, size_t out_cap)
{
    (void)self;
    (void)url_or_name;
    (void)dest_name;
    (void)out_saved_path;
    (void)out_cap;
    return OW_NET_ERR_UNSUPPORTED;
}

static void lb_destroy(ow_net_transport *self)
{
    if (self == NULL) {
        return;
    }
    lb_shutdown(self);
    free(self->impl);
    free(self);
}

static const ow_net_transport_vtbl g_loopback_vtbl = {
    "loopback",
    lb_init,
    lb_shutdown,
    lb_host,
    lb_discover,
    lb_join,
    lb_leave,
    lb_send,
    lb_poll,
    lb_local_peer_id,
    lb_get_session_desc,
    lb_set_session_desc,
    lb_download_mission,
    lb_destroy
};

ow_net_transport *ow_net_create_loopback(void)
{
    ow_net_transport *t = (ow_net_transport *)calloc(1u, sizeof(*t));
    lb_peer_impl *impl = (lb_peer_impl *)calloc(1u, sizeof(*impl));
    if (t == NULL || impl == NULL) {
        free(t);
        free(impl);
        return NULL;
    }
    t->vtbl = &g_loopback_vtbl;
    t->impl = impl;
    return t;
}
